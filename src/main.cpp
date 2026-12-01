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
#include <sstream>
#include <string_view>
#include <unordered_map>  
#include <shared_mutex>
#include <mutex>
#include <optional>


#include <cstddef>
#include <optional>
#include <shared_mutex>
#include <unordered_map>
#include <utility>

// template <typename K, typename V>
// class ThreadSafeMap {
// private:
//     std::unordered_map<K, V> map_;
//     mutable std::shared_mutex mutex_;

// public:
//     void insert(const K& key, const V& value) {
//         // Exclusive lock: blocks all other readers and writers
//         std::unique_lock lock(mutex_); 
//         map_[key] = value;
//     }

//     std::optional<V> get(const K& key) const {
//         // Shared lock: allows multiple threads to read simultaneously
//         std::shared_lock lock(mutex_); 
//         auto it = map_.find(key);
//         if (it != map_.end()) {
//             return it->second; // Return a copy, never a raw reference/pointer!
//         }
//         return std::nullopt;
//     }
// };


#include <cstddef>
#include <functional>
#include <iostream>
#include <mutex>
#include <optional>
#include <shared_mutex>
#include <thread>
#include <unordered_map>
#include <utility>
#include <vector>

template <typename K, typename V>
class ThreadSafeMap {
private:
    std::unordered_map<K, V> map_;
    mutable std::shared_mutex mutex_;

public:
    ThreadSafeMap() = default;
    ThreadSafeMap(const ThreadSafeMap&) = delete;
    ThreadSafeMap& operator=(const ThreadSafeMap&) = delete;
    ThreadSafeMap(ThreadSafeMap&&) = delete;
    ThreadSafeMap& operator=(ThreadSafeMap&&) = delete;

    // Set or overwrite a value safely under an exclusive lock
    template <typename Key, typename Val>
    void set(Key&& key, Val&& value) {
        std::unique_lock lock(mutex_);
        map_.insert_or_assign(std::forward<Key>(key), std::forward<Val>(value));
    }

    // Read a value without inserting; returns a copy so references never dangle
    std::optional<V> get(const K& key) const {
        std::shared_lock lock(mutex_);
        auto it = map_.find(key);
        if (it == map_.end()) {
            return std::nullopt;
        }
        return it->second;
    }

    // Atomically get existing value or insert default_value if missing
    template <typename Key, typename Val>
    V get_or_insert(Key&& key, Val&& default_value) {
        {
            std::shared_lock read_lock(mutex_);
            auto it = map_.find(key);
            if (it != map_.end()) {
                return it->second;
            }
        }

        std::unique_lock write_lock(mutex_);
        auto [it, inserted] = map_.try_emplace(
            std::forward<Key>(key),
            std::forward<Val>(default_value)
        );
        return it->second;
    }

    // Same as get_or_insert, but only invokes factory() when key is missing
    template <typename Key, typename Factory>
    V get_or_insert_with(Key&& key, Factory&& factory) {
        {
            std::shared_lock read_lock(mutex_);
            auto it = map_.find(key);
            if (it != map_.end()) {
                return it->second;
            }
        }

        std::unique_lock write_lock(mutex_);
        auto it = map_.find(key);
        if (it != map_.end()) {
            return it->second;
        }
        auto [inserted_it, inserted] = map_.try_emplace(
            std::forward<Key>(key),
            std::invoke(std::forward<Factory>(factory))
        );
        return inserted_it->second;
    }

    bool erase(const K& key) {
        std::unique_lock lock(mutex_);
        return map_.erase(key) > 0;
    }

    std::size_t size() const {
        std::shared_lock lock(mutex_);
        return map_.size();
    }
};

struct RespValue {
    std::string text;
    int length;
};

std::vector<RespValue> parse(std::string message, int& startPostion);

std::string readLine(std::string message, int& startPostion){
  int endPosition = message.find("\r\n", startPostion);
  std::string result = message.substr(startPostion, endPosition - startPostion);
  startPostion = endPosition + 2;
  return result; 
}



// Determine the number of elements from the RESP String
std::vector<RespValue> parseArray(std::string message, int& postion){

  //Determine the array Length
  int count = std::stoi(readLine(message, postion));

  //Initialize vector of commands. For Example ["ECHO", "hey"]
  std::vector<RespValue> resp_array(count);
  
  for (int i = 0; i < count; ++i)
  {
    std::vector<RespValue> parseResult = parse(message, postion);
    resp_array[i] = parseResult[0];

    
    std::cout << "element" << i << "=" << resp_array[i].text << std::endl;
  }
  return resp_array;
}


// Pareses the Bulk String
std::vector<RespValue>  parseBulkString(std::string message, int& postion){
  
  //Determines the length of the bulk string
  int bulkStringLength = std::stoi(readLine(message, postion));

  //Retrieves the Bulk String
  std::string bulkMessage = message.substr(postion,bulkStringLength);
  postion = postion + bulkStringLength + 2;
  RespValue RespBulkMessage = {bulkMessage, bulkStringLength};
  std::vector<RespValue> parseResult = {RespBulkMessage};
  return parseResult;
}


// Parses the Incoming Message 
std::vector<RespValue> parse(std::string message, int& postion){

  char prefix = message[postion];
  postion = postion + 1;
  switch (prefix) {
        case '$':
          return parseBulkString(message, postion);
          break;
        case '*':
          return parseArray(message, postion);
          break;
        default:
            break;

    }

  
  // Return a default message
  RespValue defaultMessage = {"+PONG\r\n", 5};
  std::vector<RespValue> defaultRespValue = {defaultMessage};
  return defaultRespValue;

  
}

std::string convertStringToBulkString(std::string parsedReply){
  std::string parsedReplyText = parsedReply;
  int parsedReplyTextLength = parsedReply.length();
  if (parsedReply == "\r\n"){
    return "$-1\r\n";
  }
  std::string result = "$" + std::to_string(parsedReplyTextLength) + "\r\n" + parsedReplyText + "\r\n";
  return result;
}

void handleClient(int client_socket, ThreadSafeMap<std::string, std::string>& client_map){
    // 6. Receive data from the client and send a reply
    char buffer[1024] = {0};
    int received = 1;

    // Loop to constantly receive multiple commands
    while (received > 0){
      received = recv(client_socket, buffer, sizeof(buffer), 0);
      // const char* reply = "+PONG\r\n"; // std::string message = std::string str(buffer); // const char* reply = parse(buffer);

      //Convert the Char buffer array to a string so it is easier to manipulate for parsing
      std::string msg(buffer, received);

      // std::cout << "Message " << msg << std::endl;
      int startPostion = 0;
      std::vector<RespValue> parsedArray = parse(msg,startPostion);
      RespValue parsedReplyCommand = parsedArray[0];
      // ThreadSafeMap<std::string, std::string> client_map;
      const char* reply_cstr;
      std::string reply;
      
      

      if(parsedReplyCommand.text == "ECHO") {
        reply = convertStringToBulkString(parsedArray[1].text);
      
      }else if (parsedReplyCommand.text == "SET"){
        client_map.set(parsedArray[1].text,parsedArray[2].text);
        std::cout << "I got " << client_map.get(parsedArray[1].text).value_or("$-1\r\n") << std::endl;
        reply = "+OK\r\n";

      }else if (parsedReplyCommand.text == "GET"){
        std::cout << "I got " << client_map.get(parsedArray[1].text).value_or("\r\n") << std::endl;
        reply = convertStringToBulkString(client_map.get(parsedArray[1].text).value_or("\r\n"));
    
      }else{
        reply = "+PONG\r\n";
      }

      reply_cstr = reply.c_str();
      send(client_socket, reply_cstr, strlen(reply_cstr), 0);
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
  
  std::cout << "Test" << std::endl;

  int connection_backlog = 5;

  if (listen(server_fd, connection_backlog) != 0) {
    std::cerr << "listen failed\n";
    return 1;
  }


  while (true){
    struct sockaddr_in client_addr;
    int client_addr_len = sizeof(client_addr);
    std::cout << "Waiting for a client to connect...\n";

    // You can use print statements as follows for debugging, they'll be visible when running tests.
    std::cout << "Logs from your program will appear here!\n";


    // 5. Accept an incoming client connection 
    int client_socket = accept(server_fd, (struct sockaddr *) &client_addr, (socklen_t *) &client_addr_len);
    std::cout << "Client connected\n";

    std::cout << "Client Socket" << client_socket <<"\n";

    if (client_socket < 0) {
        std::cerr << "Accept failed\n";
        continue; // Keep the server running even if one connection fails
    }

    ThreadSafeMap<std::string, std::string> client_map;
    // A thread is created for each connection
    std::thread clientThread(handleClient, client_socket, std::ref(client_map));

    // separates the execution thread from its std::thread object, allowing it to run independently in the background
    clientThread.detach();


  }




  // Close Sockets
  close(server_fd);

  return 0;
}
