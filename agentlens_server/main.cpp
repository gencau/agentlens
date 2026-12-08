#include <httplib.h>
#include <iostream>
#include <string>

#include "endpoints.h"
#include "github/commit.h"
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

    // Endpoints: check the request parameters here, the work is done in endpoints.cpp.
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

                // TODO: Save the repository snapshot
                send(res, handleAnalyze(repoName));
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
                send(res, handleGetCommits(repoName));
            });

    svr.set_mount_point("/", AGENTLENS_WEB_DIR);

    if (!svr.listen("localhost", 8080))
    {
        std::cerr << "Server NOT listening on port 8080, exiting" << '\n';
        return -1;
    }
    return 0;
}
