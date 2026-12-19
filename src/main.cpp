#include <iostream>
#include <cstdlib>
#include <string>
#include <cstring>
#include <unistd.h>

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

    bool contains(const K& key) const {
        std::shared_lock<std::shared_mutex> lock(mutex_);
        return map_.find(key) != map_.end();
    }

};

struct SharedState {
    ThreadSafeMap<std::string, std::string> client_map;
    ThreadSafeMap<std::string, long long> expiry_map;
    ThreadSafeMap<std::string, std::vector<std::string>> listKey_map;
};

std::vector<std::string> parse(std::string message, int& startPostion);

std::string readLine(std::string message, int& startPostion){
  int endPosition = message.find("\r\n", startPostion);
  std::string result = message.substr(startPostion, endPosition - startPostion);
  startPostion = endPosition + 2;
  return result; 
}

// Determine the number of elements from the RESP String
std::vector<std::string> parseArray(std::string message, int& postion){

  //Determine the array Length
  int count = std::stoi(readLine(message, postion));

  //Initialize vector of commands. For Example ["ECHO", "hey"]
  std::vector<std::string> resp_array(count);
  
  for (int i = 0; i < count; ++i)
  {
    std::vector<std::string> parseResult = parse(message, postion);
    resp_array[i] = parseResult[0];

    
    // std::cout << "element" << i << "=" << resp_array[i].text << std::endl;
  }
  return resp_array;
}

// Pareses the Bulk String
std::vector<std::string>  parseBulkString(std::string message, int& postion){
  
  //Determines the length of the bulk string
  int bulkStringLength = std::stoi(readLine(message, postion));

  //Retrieves the Bulk String
  std::string bulkMessage = message.substr(postion,bulkStringLength);
  postion = postion + bulkStringLength + 2;
  // std::string RespBulkMessage = bulkMessage;
  std::vector<std::string> parseResult = {bulkMessage};
  return parseResult;
}

// Parses the Incoming Message 
std::vector<std::string> parse(std::string message, int& postion){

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
  std::string defaultMessage = "+PONG\r\n";
  std::vector<std::string> defaultRespValue = {defaultMessage};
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

std::string setCommand(ThreadSafeMap<std::string, std::string>& client_map, ThreadSafeMap<std::string, long long>& expiry_map, std::vector<std::string> parsedArray){
  std::string key =  parsedArray[1];
  std::string value =  parsedArray[2];
  client_map.set(key,value);

  if (parsedArray.size() > 3){
    std::string expType = parsedArray[3];
    int expLength = std::stoi(parsedArray[4]);
      // std::cout << key << value << expType << std::endl;

    // 1. Get the current time point from the system clock
    auto now = std::chrono::system_clock::now();

    // 2. Convert it to a duration since the Unix epoch (Jan 1, 1970) in milliseconds
    long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(
          now.time_since_epoch()
      ).count();

    if (expType == "EX"){
      expiry_map.set(key, ms + (expLength * 1000));
      
    }else if(expType == "PX"){
      expiry_map.set(key, ms + expLength);
    }

  }
  return "+OK\r\n";
}


std::string getCommand(ThreadSafeMap<std::string, std::string>& client_map, ThreadSafeMap<std::string, long long>& expiry_map, std::vector<std::string> parsedArray){
  std::cout << "Run Get Command" << std::endl;
  std::string key =  parsedArray[1];
  std::cout << "key =" << key << std::endl;
  
  // 1. Get the current time point from the system clock
  auto now = std::chrono::system_clock::now();

  std::cout << "Line Runs" << std::endl;

  // 2. Convert it to a duration since the Unix epoch (Jan 1, 1970) in milliseconds
  long long ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        now.time_since_epoch()
    ).count();

  std::cout << "ms =" << ms << std::endl;
  long long expiryTime = expiry_map.get(key).value_or(ms+10000);


  std::cout << "Expiry Time = " << expiryTime << std::endl;

  if (ms > expiryTime){
    return "$-1\r\n";
  }else{
    return convertStringToBulkString(client_map.get(key).value_or("\r\n"));
  }
}

std::string rpushCommand(ThreadSafeMap<std::string, std::vector<std::string>> &listKey_map, const std::vector<std::string> &parsedArray){

  std::string list_key = parsedArray[1];
  std::vector<std::string> new_list;
  if (!listKey_map.contains(list_key)){
    listKey_map.set(list_key,new_list);
  }

  std::vector<std::string> rpush_list = listKey_map.get(list_key).value_or(std::vector<std::string>{});
  
  for (size_t i = 2; i < parsedArray.size(); i++)
  {
    rpush_list.push_back(parsedArray[i]);
  }

  for (const std::string& word : rpush_list) {
        std::cout << word << '\n';
  }

  listKey_map.set(list_key, rpush_list);
  
  std::string elementSize = ":"  + std::to_string(rpush_list.size()) + "\r\n";
  return elementSize;

}

std::string lrangeCommand(ThreadSafeMap<std::string, std::vector<std::string>> &listKey_map, const std::vector<std::string> &parsedArray){
  std::cout << "LrangeCommand Running\n";
  //std::cout << "List Size" << list_key.size() << std::endl;
  std::vector<std::string> lrange_list = listKey_map.get(parsedArray[1]).value_or(std::vector<std::string>{});
  if (lrange_list.empty() ){
    return "*0\r\n";
  }

  int startIndex = std::stoi(parsedArray[2]);
  int stopIndex = std::stoi(parsedArray[3]);


  if (startIndex < 0){
    startIndex = lrange_list.size() + startIndex;
    if (startIndex < 0){
      startIndex = 0;
    }
  }

  if (stopIndex < 0){
    stopIndex = lrange_list.size() + stopIndex;
    if (stopIndex < 0){
      stopIndex = 0;
    }
  }

  

  
  if (startIndex > stopIndex){
    return "*0\r\n";
  }

  if (startIndex >= lrange_list.size()){
    return "*0\r\n";
  }


  if (stopIndex > lrange_list.size()){
    stopIndex = lrange_list.size()-1;
  }

  std::cout << "Start Index" << startIndex << std::endl;

  std::cout << "Stop Index" << stopIndex << std::endl;
  
  int respArraySize = stopIndex - startIndex + 1;

  // *<number-of-elements>\r\n<element-1>...<element-n>
  // $<length>\r\n<data>\r\n
  // *2\r\n $5\r\nhello\r\n $5\r\nworld\r\n

  std::string respArray = "*" + std::to_string(respArraySize) + "\r\n";
 

  for (size_t i = startIndex; i < stopIndex+1; i++)
  {
    /* code */
    respArray = respArray + "$" + std::to_string(lrange_list[i].length()) + "\r\n" + lrange_list[i] + "\r\n";
  }
  

  return respArray;
}


std::string lpushCommand(ThreadSafeMap<std::string, std::vector<std::string>> &listKey_map, const std::vector<std::string> &parsedArray){

  std::string list_key = parsedArray[1];
  std::vector<std::string> new_list;
  if (!listKey_map.contains(list_key)){
    listKey_map.set(list_key,new_list);
  }

  std::vector<std::string> rpush_list = listKey_map.get(list_key).value_or(std::vector<std::string>{});
  
  for (size_t i = 2; i < parsedArray.size(); i++)
  {
    rpush_list.insert(rpush_list.begin(), parsedArray[i]);
  }

  for (const std::string& word : rpush_list) {
        std::cout << word << '\n';
  }

  listKey_map.set(list_key, rpush_list);
  
  std::string elementSize = ":"  + std::to_string(rpush_list.size()) + "\r\n";
  return elementSize;

}


std::string llenCommand(ThreadSafeMap<std::string, std::vector<std::string>> &listKey_map, const std::vector<std::string> &parsedArray){

  std::string list_key = parsedArray[1];
  std::vector<std::string> new_list = listKey_map.get(list_key).value_or(std::vector<std::string>{});
  std::string elementSize = ":"  + std::to_string(new_list.size()) + "\r\n";
  return elementSize;

}

// std::string convertListtoRespArray(int respArraySize,const std::vector<std::string> &respList ){
// }

std::string lpopCommand(ThreadSafeMap<std::string, std::vector<std::string>> &listKey_map, const std::vector<std::string> &parsedArray){

  std::string list_key = parsedArray[1];
  
  std::vector<std::string> existing_list = listKey_map.get(list_key).value_or(std::vector<std::string>{});
  if(existing_list.size() == 0){
    return "$-1\r\n";
  }

  int respArraySize;
  if (parsedArray.size() > 2){
    respArraySize = std::stoi(parsedArray[2]);
  }else{
    respArraySize = 1;
  }

  // *<number-of-elements>\r\n<element-1>...<element-n>
  // $<length>\r\n<data>\r\n
  // *2\r\n $5\r\nhello\r\n $5\r\nworld\r\n

  std::string respArray = "*" + std::to_string(respArraySize) + "\r\n";
  std::string first_elelment;

  for (size_t i = 0; i < respArraySize; i++)
  {
    first_elelment = std::move(existing_list.front());
    existing_list.erase(existing_list.begin());
    respArray = respArray + "$" + std::to_string(first_elelment.length()) + "\r\n" + first_elelment + "\r\n";
  }

  listKey_map.set(list_key, existing_list);
  

  if (respArraySize == 1){
    return convertStringToBulkString(first_elelment);
  }

  return respArray;
}



void handleClient(int client_socket, SharedState& shared_state){
    // 6. Receive data from the client and send a reply
    char buffer[1024] = {0};
    int received = 1;

    // Loop to constantly receive multiple commands
    while (received > 0){
      received = recv(client_socket, buffer, sizeof(buffer), 0);
      // const char* reply = "+PONG\r\n"; // std::string message = std::string str(buffer); // const char* reply = parse(buffer);

      //Convert the Char buffer array to a string so it is easier to manipulate for parsings
      std::string msg(buffer, received);

      // std::cout << "Message " << msg << std::endl;
      int startPostion = 0;
      std::vector<std::string> parsedArray = parse(msg,startPostion);
      std::string parsedReplyCommand = parsedArray[0];
      const char* reply_cstr;
      std::string reply;
      

      if(parsedReplyCommand == "ECHO") {
        reply = convertStringToBulkString(parsedArray[1]);
      }else if (parsedReplyCommand == "SET"){
        reply = setCommand(shared_state.client_map,shared_state.expiry_map, parsedArray);
      }else if (parsedReplyCommand == "GET"){        
        reply = getCommand(shared_state.client_map,shared_state.expiry_map, parsedArray);
      }else if (parsedReplyCommand == "RPUSH"){
        reply = rpushCommand(shared_state.listKey_map, parsedArray);
      }else if (parsedReplyCommand == "LRANGE"){
        reply = lrangeCommand(shared_state.listKey_map, parsedArray);
      }else if (parsedReplyCommand == "LPUSH"){
        reply = lpushCommand(shared_state.listKey_map, parsedArray);
      }else if (parsedReplyCommand == "LLEN"){
        reply = llenCommand(shared_state.listKey_map, parsedArray);
      }else if (parsedReplyCommand == "LPOP"){
        reply = lpopCommand(shared_state.listKey_map, parsedArray);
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

    // ThreadSafeMap<std::string, std::string> client_map;
    // ThreadSafeMap<std::string, long long> expiry_map;

    SharedState shared_state;
    // A thread is created for each connection
    //std::thread clientThread(handleClient, client_socket, std::ref(client_map),std::ref(expiry_map));
    std::thread clientThread(handleClient, client_socket, std::ref(shared_state));

    // separates the execution thread from its std::thread object, allowing it to run independently in the background
    clientThread.detach();


  }




  // Close Sockets
  close(server_fd);

  return 0;
}
