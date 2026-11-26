#include <iostream>
#include <httplib.h>

using namespace httplib;

int main() 
{
  Server svr;

  if (!svr.is_valid()) 
  {
    std::cout << "Server error!" << "\n";
    return -1;
  }

  svr.Get("/api/health", [=](const Request & /*req*/, Response &res) {
    res.set_content("{'status':'ok'}\n", "text/json");
    res.status = 200;
  });

  svr.listen("localhost", 8080);

  return 0;
}