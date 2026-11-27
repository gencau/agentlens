#include <iostream>
#include <vector>
#include <httplib.h>
#include <nlohmann/json.hpp>

using namespace httplib;
using nlohmann::json;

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

      json object;
      object["repo"] = repo_name;
      object["count"] = 1;

      json file;
      file["path"] = "CLAUDE.md";
      file["type"] = "Context";

      json files = json::array({file});
      object["files"] = files;

      res.set_content(object.dump(), "application/json");
      res.status = 200;
  });

  if (svr.listen("localhost", 8080) == false)
  {
    std::cerr << "Server NOT listening on port 8080, exiting" << '\n';
    return -1;
  }
  return 0;
}