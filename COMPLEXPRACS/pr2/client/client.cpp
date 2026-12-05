#include <iostream>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <unistd.h>

using namespace std;

int main() {
    int client_sc = socket(AF_INET, SOCK_STREAM, 0);

    if (client_sc == -1) {
        cerr << "Socket creation failed" << endl;
        return 1;
    }
}