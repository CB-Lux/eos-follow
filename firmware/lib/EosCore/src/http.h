// Minimal HTTP/1.1 request parsing and responses (shared by the Teensy and host servers).
#pragma once

#include <cstddef>
#include <cstdint>
#include <map>
#include <string>

namespace eos {

struct HttpRequest {
  std::string method;
  std::string path;                            // without query, URL-decoded
  std::map<std::string, std::string> query;    // URL-decoded
  std::map<std::string, std::string> headers;  // lower-case names
  std::string body;

  std::string param(const std::string &name) const {
    auto it = query.find(name);
    return it == query.end() ? "" : it->second;
  }
};

struct HttpResponse {
  int status = 200;
  std::string contentType = "application/json";
  std::string body;
  std::string extraHeaders;  // each line ending in \r\n

  static HttpResponse json(const std::string &body, int status = 200) {
    HttpResponse r;
    r.status = status;
    r.body = body;
    return r;
  }
  static HttpResponse error(int status, const std::string &message);

  // Status line + headers (Connection: close) + body.
  std::string serialize() const;
};

// Incremental parser: feed bytes until state() is Done or Error.
class HttpParser {
 public:
  enum class State { Headers, Body, Done, Error };

  explicit HttpParser(size_t maxBody = 256 * 1024) : maxBody_(maxBody) {}

  State feed(const uint8_t *data, size_t len);
  State state() const { return state_; }
  const HttpRequest &request() const { return req_; }
  int errorStatus() const { return errorStatus_; }
  void reset();

 private:
  bool parseHead();
  State state_ = State::Headers;
  std::string head_;
  size_t contentLength_ = 0;
  size_t maxBody_;
  int errorStatus_ = 400;
  HttpRequest req_;
};

std::string urlDecode(const std::string &s);
const char *statusText(int status);
const char *mimeType(const std::string &path);

}  // namespace eos
