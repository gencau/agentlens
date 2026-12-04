#include "../agentlens_core/agent_configs/config_files.h"
#include "../agentlens_core/json/parser.h"
#include <filesystem>
#include <httplib.h>
#include <iostream>
#include <nlohmann/json.hpp>
#include <vector>

#include "github_request.h"
#include "logging/logging.h"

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

    // Add logging
    svr.set_logger(
        [](const Request &req, const Response &res)
        {
            logLine(req.remote_addr + "  " + req.method + " " + req.path + "  -> " +
                    std::to_string(res.status));
        });

    svr.set_error_logger(
        [](const Error &err, const Request *req)
        {
            logLine("connection error: " + httplib::to_string(err) +
                    (req ? "  (" + req->method + " " + req->path + ")" : ""));
        });

    svr.set_exception_handler(
        [](const Request &req, Response &res, std::exception_ptr ep)
        {
            try
            {
                std::rethrow_exception(ep);
            }
            catch (const std::exception &e)
            {
                logLine("exception in " + req.path + ": " + e.what());
            }
            catch (...)
            {
                logLine("unknown exception in " + req.path);
            }
            res.status = 500;
            res.set_content(R"({"error":"internal server error"})", "application/json");
        });

    // Endpoint definitions
    svr.Get("/api/health",
        [](const Request & /*req*/, Response &res)
        {
            json object;
            object["status"] = 200;
            res.set_content(object.dump(), "application/json");
            res.status = 200;
        });

    svr.Get("/api/repos",
        [](const Request &req, Response &res)
        {
            if (req.has_param("owner") == false)
            {
                res.status = 400;
                res.set_content(R"({"error":"missing 'owner' param"})", "application/json");
                return;
            }
            std::string owner(req.get_param_value("owner"));
            // Process GitHub request for completion
            auto [repos, metadata] = getReposForOwner(owner);

            if (metadata.responseStatus != 200)
            {
                json error;
                error["error"] = metadata.error;
                res.status = metadata.responseStatus;
                res.set_content(error.dump(), "application/json");
                return;
            }

            json response;
            response["owner"] = owner;
            response["complete"] = metadata.complete;
            response["repos"] = repos;

            res.status = 200;
            res.set_content(response.dump(), "application/json");
        });

    svr.Get("/api/analyze",
        [](const Request &req, Response &res)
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

            GitHubRepo gitHubRepo;
            GitHubResponse resp = getGitHubRepo(repo_name, gitHubRepo);
            if (resp.responseStatus == 200)
            {
                // Get main branch
                GitHubMetadata metadata = gitHubRepo.m_metadata;
                std::string defaultBranch = metadata.defaultBranch;
                getCommitSHA(gitHubRepo.m_repoName, defaultBranch, metadata);

                // now get the json tree
                tuple<GitHubResponse, GitHubMetadata> tree =
                    getGitHubTree(gitHubRepo.m_repoName, metadata.commitSha);
                GitHubMetadata treeMetadata;
                GitHubResponse response;

                tie(response, treeMetadata) = tree;

                if (response.responseStatus == 200)
                {
                    json jsonTree = response.body;
                    std::vector<GitHubTreeFile> files = parseFilesFromJson(jsonTree);
                    std::vector<json> agentConfigs;

                    for (const auto& file : files)
                    {
                        // now get list of agent configuration files
                        if (auto type = classifyConfig(file.path))
                        {
                            std::string link("");
                            if (treeMetadata.commitSha.empty())
                                link = "https://github.com/" + repo_name + "/blob/" + defaultBranch + "/" + file.path.string();
                            else
                                // Convert path to link, use perma-link (commit sha) for this revision
                                link = "https://github.com/" + repo_name + "/blob/" + treeMetadata.commitSha + "/" + file.path.string();

                            if (file.optSize.has_value())
                            {
                                ConfigFile config(file.path, *type, file.optSize.value());
                                json toJsonFile =  config;
                                toJsonFile["link"] = link;
                                agentConfigs.emplace_back(toJsonFile);
                            }
                            else
                            {
                                // do not add invalid files
                                std::cerr << "Got invalid file: " << file.path.string() << " not added!" << "\n";
                            }
                        }
                    }

                    // Now build the response
                    json reply;
                    reply["repository"] = repo_name;
                    reply["branch"] = defaultBranch;
                    reply["complete"] = response.complete;
                    reply["count"] = agentConfigs.size();
                    reply["files"] = agentConfigs;

                    res.set_content(json(reply).dump(), "application/json");
                    res.status = 200;
                }
                else
                {
                    // something wong
                    res.set_content("Could not get tree for repository " + repo_name + ": " +
                                        response.error,
                                    "text/html");
                    res.status = response.responseStatus;
                }
            }
            else
            {
                // something weally wong
                res.set_content(resp.error, "text/html");
                res.status = resp.responseStatus;
            }
        });

    svr.set_mount_point("/", AGENTLENS_WEB_DIR);

    if (svr.listen("localhost", 8080) == false)
    {
        std::cerr << "Server NOT listening on port 8080, exiting" << '\n';
        return -1;
    }
    return 0;
}