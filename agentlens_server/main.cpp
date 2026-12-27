#include <httplib.h>
#include <iostream>
#include <string>

#include "handlers/endpoints.h"
#include "logging/logging.h"

using namespace httplib;

// AGENTLENS_CERT_DIR is set by CMake (see agentlens_server/CMakeLists.txt).
static const std::string SERVER_CERT_FILE = std::string(AGENTLENS_CERT_DIR) + "/cert.pem";
static const std::string SERVER_PRIVATE_KEY_FILE = std::string(AGENTLENS_CERT_DIR) + "/key.pem";

static void send(Response &res, const ApiResponse &api)
{
    res.status = api.status;
    res.set_content(api.body, api.contentType);
}

int main()
{
    SSLServer svr(SERVER_CERT_FILE.c_str(), SERVER_PRIVATE_KEY_FILE.c_str());

    if (!svr.is_valid())
    {
        std::cout << "Server error!" << "\n";
        return -1;
    }

    // Logging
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
            send(res, errorResponse(500, "internal server error"));
        });

    // Endpoints: check the request parameters here, the work is done in the core/*_handler(s).cpp files.
    svr.Get("/api/health", [](const Request &, Response &res) { send(res, handleHealth()); });

    svr.Get("/api/repos",
            [](const Request &req, Response &res)
            {
                if (!req.has_param("owner"))
                    return send(res, errorResponse(400, "missing 'owner' param"));

                send(res, handleRepos(req.get_param_value("owner")));
            });

    svr.Get("/api/analyze",
            [](const Request &req, Response &res)
            {
                if (!req.has_param("repo"))
                    return send(res, errorResponse(400, "missing 'repo' param"));

                std::string repoName = req.get_param_value("repo");
                if (repoName.find('/') == std::string::npos)
                    return send(res, errorResponse(400, "invalid 'repo' param"));

                const std::string sha = req.get_param_value("sha");
                send(res, handleAnalyze(repoName, sha, req.get_param_value("preview") == "1",
                                        req.is_connection_closed));
            });

    svr.Get("/api/getcommits",
            [](const Request &req, Response &res)
            {
                if (!req.has_param("repo"))
                    return send(res, errorResponse(400, "missing 'repo' param"));

                std::string repoName = req.get_param_value("repo");
                if (repoName.find('/') == std::string::npos)
                    return send(res, errorResponse(400, "invalid 'repo' param"));


                // TODO: save the commits with the repository snapshot
                // The commit the page analyzed; checked by the handler.
                std::string sha = req.has_param("sha") ? req.get_param_value("sha") : "";
                send(res, handleGetCommits(repoName, sha));
            });

    svr.Get("/api/codeevolution",
            [](const Request &req, Response &res)
            {
                if (!req.has_param("repo"))
                    return send(res, errorResponse(400, "missing 'repo' param"));

                std::string repoName = req.get_param_value("repo");
                if (repoName.find('/') == std::string::npos)
                    return send(res, errorResponse(400, "invalid 'repo' param"));

                // The commit the page analyzed; checked by the handler.
                std::string sha = req.has_param("sha") ? req.get_param_value("sha") : "";
                send(res, handleCodeEvolution(repoName, sha, req.is_connection_closed));
            });

    svr.Get("/api/references",
            [](const Request &req, Response &res)
            {
                if (!req.has_param("repo"))
                    return send(res, errorResponse(400, "missing 'repo' param"));

                std::string repoName = req.get_param_value("repo");
                if (repoName.find('/') == std::string::npos)
                    return send(res, errorResponse(400, "invalid 'repo' param"));

                // The commit the page analyzed; checked by the handler.
                std::string sha = req.has_param("sha") ? req.get_param_value("sha") : "";
                send(res, handleReferences(repoName, sha));
            });

    svr.Get("/api/topics",
            [](const Request &req, Response &res)
            {
                if (!req.has_param("repo"))
                    return send(res, errorResponse(400, "missing 'repo' param"));

                std::string repoName = req.get_param_value("repo");
                if (repoName.find('/') == std::string::npos)
                    return send(res, errorResponse(400, "invalid 'repo' param"));

                // The commit the page analyzed; checked by the handler.
                std::string sha = req.has_param("sha") ? req.get_param_value("sha") : "";
                send(res, handleTopics(repoName, sha));
            });

    svr.Get("/api/permissions",
            [](const Request &req, Response &res)
            {
                if (!req.has_param("repo"))
                    return send(res, errorResponse(400, "missing 'repo' param"));

                std::string repoName = req.get_param_value("repo");
                if (repoName.find('/') == std::string::npos)
                    return send(res, errorResponse(400, "invalid 'repo' param"));

                // The commit the page analyzed; checked by the handler.
                std::string sha = req.has_param("sha") ? req.get_param_value("sha") : "";
                send(res, handlePermissions(repoName, sha));
            });

    svr.Get("/api/permission-history",
            [](const Request &req, Response &res)
            {
                const std::string repo = req.get_param_value("repo");
                const size_t slash = repo.find('/');
                if (slash == std::string::npos || slash == 0 || slash + 1 == repo.size() ||
                    repo.find('/', slash + 1) != std::string::npos || repo.find("..") != std::string::npos ||
                    repo.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789-._/") != std::string::npos)
                    return send(res, errorResponse(400, "invalid 'repo' param"));
                send(res, handlePermissionHistory(repo, req.get_param_value("sha"), req.get_param_value("base"),
                                                  req.is_connection_closed));
            });

    // The web files, which the browser must check for a newer version before using its copy.
    svr.set_mount_point("/", AGENTLENS_WEB_DIR, {{"Cache-Control", "no-cache"}});

    if (!svr.listen("localhost", 8080))
    {
        std::cerr << "Server NOT listening on port 8080, exiting" << '\n';
        return -1;
    }
    return 0;
}
