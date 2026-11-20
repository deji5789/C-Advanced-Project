#include <iostream>
#include <cstdlib>
#include <string>
#include <cstring>
#include <unistd.h>
#include <sys/types.h>
#include <sys/socket.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <vector>
#include <thread>

int handleClient(int server_fd){

  struct sockaddr_in client_addr;
  int client_addr_len = sizeof(client_addr);
  std::cout << "Waiting for a client to connect...\n";

  // You can use print statements as follows for debugging, they'll be visible when running tests.
  std::cout << "Logs from your program will appear here!\n";


  // 5. Accept an incoming client connection 
  int client_socket = accept(server_fd, (struct sockaddr *) &client_addr, (socklen_t *) &client_addr_len);
  std::cout << "Client connected\n";

  // 6. Receive data from the client and send a reply
  char buffer[1024] = {0};
  int received = 1;

  // Loop to constantly receive multiple commands
  while (received > 0){
    received = recv(client_socket, buffer, sizeof(buffer), 0);
    const char* reply = "+PONG\r\n";
    send(client_socket, reply, strlen(reply), 0);
  }

}


int main(int argc, char **argv) {
  // Flush after every std::cout / std::cerr
  std::cout << std::unitbuf;
  std::cerr << std::unitbuf;
  
  // 1. Create a TCP Socket
  int server_fd = socket(AF_INET, SOCK_STREAM, 0);
  if (server_fd < 0) {
   std::cerr << "Failed to create server socket\n";
   return 1;
  }
  
  // Since the tester restarts your program quite often, setting SO_REUSEADDR
  // ensures that we don't run into 'Address already in use' errors
  int reuse = 1;
  if (setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &reuse, sizeof(reuse)) < 0) {
    std::cerr << "setsockopt failed\n";
    return 1;
  }
  
  // 2. Define Server Address and Port (6379)
  struct sockaddr_in server_addr;
  server_addr.sin_family = AF_INET;
  server_addr.sin_addr.s_addr = INADDR_ANY;
  server_addr.sin_port = htons(6379);
  
  // 3. Bind the socket to the IP and Port
  if (bind(server_fd, (struct sockaddr *) &server_addr, sizeof(server_addr)) != 0) {
    std::cerr << "Failed to bind to port 6379\n";
    return 1;
  }
  

  // 4. Start Listing for connections (backlog of 5)
  int connection_backlog = 5;
  if (listen(server_fd, connection_backlog) != 0) {
    std::cerr << "listen failed\n";
    return 1;
  }

  for (int i = 0; i < connection_backlog; ++i)
  {
    std::thread clientThread1(handleClient, server_fd);
    clientThread1.detach();
  }


  // std::thread clientThread1(handleClient, server_fd);
  // std::thread clientThread2(handleClient, server_fd);
  // std::thread clientThread3(handleClient, server_fd);
  
  
  // clientThread2.join();
  // clientThread3.join();




  // Close Sockets
  close(server_fd);

  return 0;
}
