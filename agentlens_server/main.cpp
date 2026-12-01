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

            GitHubRepo gitHubRepo = getGitHubRepo(repo_name);
            if (gitHubRepo.m_metadata.responseStatus == 200)
            {
                // Get main branch
                GitHubMetadata metadata = gitHubRepo.m_metadata;
                std::string defaultBranch = metadata.defaultBranch;

                // now get the json tree
                tuple<optional<json>, GitHubMetadata> tree =
                    getGitHubTree(gitHubRepo.m_repoName, defaultBranch);
                GitHubMetadata treeMetadata;
                optional<json> optTree;

                tie(optTree, treeMetadata) = tree;

                if (optTree.has_value())
                {
                    json jsonTree = optTree.value();
                    std::vector<std::filesystem::path> files = parseFilesFromJson(jsonTree);
                    std::vector<json> agentConfigs;

                    for (const auto& file : files)
                    {
                        // now get list of agent configuration files
                        if (auto type = classifyConfig(file))
                        {
                            // Convert path to link
                            std::string link = "https://github.com/" + repo_name + "/blob/" + defaultBranch + "/" + file.string();

                            ConfigFile config(file, *type);
                            json toJsonFile;
                            toJson(toJsonFile, config);
                            toJsonFile["link"] = link;
                            agentConfigs.emplace_back(toJsonFile);
                        }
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
                    // something wong
                    res.set_content("Could not get tree for repository " + repo_name + ": " +
                                        treeMetadata.error,
                                    "text/html");
                    res.status = treeMetadata.responseStatus;
                }
            }
            else
            {
                // something weally wong
                res.set_content(gitHubRepo.m_metadata.error, "text/html");
                res.status = gitHubRepo.m_metadata.responseStatus;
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