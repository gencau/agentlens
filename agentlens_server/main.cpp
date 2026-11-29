#include <iostream>
#include <vector>
#include <httplib.h>
#include <nlohmann/json.hpp>
#include <filesystem>
#include "../agentlens_core/json/parser.h"
#include "../agentlens_core/agent_configs/config_files.h"

#include "github_request.h"

using namespace httplib;
using nlohmann::json;
using namespace std;

// AGENTLENS_CERT_DIR is set by CMake (see agentlens_server/CMakeLists.txt).
static const std::string SERVER_CERT_FILE = std::string(AGENTLENS_CERT_DIR) + "/cert.pem";
static const std::string SERVER_PRIVATE_KEY_FILE = std::string(AGENTLENS_CERT_DIR) + "/key.pem";

int main() 
{
  SSLServer svr(SERVER_CERT_FILE.c_str(), SERVER_PRIVATE_KEY_FILE.c_str());

  if (!svr.is_valid()) 
  {
    std::cout << "Server error!" << "\n";
    return -1;
  }

  svr.Get("/api/health", [](const Request & /*req*/, Response &res) 
  {
    json object;
    object["status"] = 200;
    res.set_content(object.dump(), "application/json");
    res.status = 200;
  });

  svr.Get("/api/analyze", [](const Request & req, Response &res) 
  {
      if (req.has_param("repo") == false)
      {
        res.status = 400;
        res.set_content(R"({"error":"missing 'repo' param"})", "application/json");
        return;
      }
      std::string repo_name(req.get_param_value("repo"));

      // in the end this will have to validate the name is valid
      // against available GitHub repos.
      if (repo_name.empty() || repo_name.find("/") == std::string::npos)
      {
        res.status = 400;
        res.set_content(R"({"error":"invalid 'repo' param"})", "application/json");
        return;
      }

      std::optional<GitHubRepo> metadataOpt;
      if ((metadataOpt = getGitHubRepo(repo_name)).has_value())
      {
        // Get repo metadata
        GitHubRepo gitHubRepo = metadataOpt.value();

        // Get main branch
        GitHubMetadata metadata = gitHubRepo.m_metadata;
        std::string defaultBranch = metadata.defaultBranch;

        // now get the json tree
        tuple<optional<json>,GitHubMetadata> tree = getGitHubTree(gitHubRepo.m_repoName, defaultBranch);
        GitHubMetadata treeMetadata;
        optional<json> optTree;

        tie(optTree, treeMetadata) = tree;

        if (optTree.has_value())
        {
            json jsonTree = optTree.value();
            if (jsonTree.is_discarded() == false)
            {
                std::vector<std::filesystem::path> files = parseFilesFromJson(jsonTree);
                std::vector<std::filesystem::path> agentConfigs;

                for (auto file : files)
                {
                    // now get list of agent configuration files
                    if (auto type = classifyConfig(file))
                        agentConfigs.push_back(file);
                }

                // Now build the response
                json response;
                response["repository"] = repo_name;
                response["branch"] = defaultBranch;
                response["complete"] = treeMetadata.complete;
                response["count"] = agentConfigs.size();
                response["files"] = agentConfigs;

                res.set_content(json(response).dump(), "application/json");
                res.status = 200;
            }
            else
            {
                res.set_content("Invalid JSON!", "text/html");
                res.status = 400;
            }
        }
        else
        {
            // something wong
            res.set_content("Could not get tree for repository " + repo_name + metadata.error, "text/html");
            res.status = metadata.responseStatus;
        }
      }
      else
      {
        res.set_content("Invalid repository name.", "text/html");
        res.status = 400;
      }
  });

  if (svr.listen("localhost", 8080) == false)
  {
    std::cerr << "Server NOT listening on port 8080, exiting" << '\n';
    return -1;
  }
  return 0;
}