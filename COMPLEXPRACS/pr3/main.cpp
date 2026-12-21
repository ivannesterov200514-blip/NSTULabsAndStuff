#include "api/api.h"

int main() {
    httplib::Server server;
    server.Get("/health/live", healthLive);

    server.listen("0.0.0.0", 8081);
    
    return 0;
}