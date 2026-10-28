#include "http.h"

#include <algorithm>
#include <cctype>
#include <cstdlib>

namespace eos {

namespace {

constexpr size_t kMaxHead = 4096;

std::string lower(std::string s) {
  for (auto &c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
  return s;
}

std::string trim(const std::string &s) {
  size_t a = s.find_first_not_of(" \t");
  size_t b = s.find_last_not_of(" \t\r");
  return a == std::string::npos ? "" : s.substr(a, b - a + 1);
}

bool endsWith(const std::string &s, const char *suffix) {
  std::string suf(suffix);
  return s.size() >= suf.size() && s.compare(s.size() - suf.size(), suf.size(), suf) == 0;
}

}  // namespace

std::string urlDecode(const std::string &s) {
  std::string out;
  out.reserve(s.size());
  for (size_t i = 0; i < s.size(); ++i) {
    if (s[i] == '+') {
      out += ' ';
    } else if (s[i] == '%' && i + 2 < s.size() && std::isxdigit(static_cast<unsigned char>(s[i + 1])) &&
               std::isxdigit(static_cast<unsigned char>(s[i + 2]))) {
      out += static_cast<char>(std::strtol(s.substr(i + 1, 2).c_str(), nullptr, 16));
      i += 2;
    } else {
      out += s[i];
    }
  }
  return out;
}

HttpParser::State HttpParser::feed(const uint8_t *data, size_t len) {
  size_t i = 0;
  while (i < len && state_ == State::Headers) {
    head_ += static_cast<char>(data[i++]);
    if (head_.size() > kMaxHead) {
      errorStatus_ = 431;
      return state_ = State::Error;
    }
    if (head_.size() >= 4 && head_.compare(head_.size() - 4, 4, "\r\n\r\n") == 0) {
      if (!parseHead()) return state_ = State::Error;
      state_ = contentLength_ ? State::Body : State::Done;
    }
  }
  if (state_ == State::Body && i < len) {
    size_t take = std::min(len - i, contentLength_ - req_.body.size());
    req_.body.append(reinterpret_cast<const char *>(data + i), take);
  }
  if (state_ == State::Body && req_.body.size() >= contentLength_) state_ = State::Done;
  return state_;
}

bool HttpParser::parseHead() {
  size_t lineEnd = head_.find("\r\n");
  std::string line = head_.substr(0, lineEnd);
  size_t sp1 = line.find(' ');
  size_t sp2 = line.find(' ', sp1 + 1);
  if (sp1 == std::string::npos || sp2 == std::string::npos) return false;
  req_.method = line.substr(0, sp1);
  std::string target = line.substr(sp1 + 1, sp2 - sp1 - 1);

  size_t q = target.find('?');
  req_.path = urlDecode(target.substr(0, q));
  if (q != std::string::npos) {
    std::string qs = target.substr(q + 1);
    size_t start = 0;
    while (start <= qs.size()) {
      size_t amp = qs.find('&', start);
      if (amp == std::string::npos) amp = qs.size();
      std::string pair = qs.substr(start, amp - start);
      if (!pair.empty()) {
        size_t eq = pair.find('=');
        req_.query[urlDecode(pair.substr(0, eq))] = eq == std::string::npos ? "" : urlDecode(pair.substr(eq + 1));
      }
      start = amp + 1;
    }
  }

  size_t pos = lineEnd + 2;
  while (pos < head_.size()) {
    size_t end = head_.find("\r\n", pos);
    if (end == std::string::npos || end == pos) break;
    std::string h = head_.substr(pos, end - pos);
    size_t colon = h.find(':');
    if (colon != std::string::npos) req_.headers[lower(trim(h.substr(0, colon)))] = trim(h.substr(colon + 1));
    pos = end + 2;
  }

  auto cl = req_.headers.find("content-length");
  if (cl != req_.headers.end()) {
    long n = std::strtol(cl->second.c_str(), nullptr, 10);
    if (n < 0 || static_cast<size_t>(n) > maxBody_) {
      errorStatus_ = 413;
      return false;
    }
    contentLength_ = static_cast<size_t>(n);
  }
  return true;
}

void HttpParser::reset() {
  state_ = State::Headers;
  head_.clear();
  contentLength_ = 0;
  errorStatus_ = 400;
  req_ = HttpRequest();
}

HttpResponse HttpResponse::error(int status, const std::string &message) {
  std::string escaped;
  for (char c : message) {
    if (c == '"' || c == '\\') escaped += '\\';
    if (static_cast<unsigned char>(c) >= 0x20) escaped += c;
  }
  return json("{\"error\":\"" + escaped + "\"}", status);
}

std::string HttpResponse::serialize() const {
  std::string out = "HTTP/1.1 " + std::to_string(status) + " " + statusText(status) + "\r\n";
  out += "Content-Type: " + contentType + "\r\n";
  out += "Content-Length: " + std::to_string(body.size()) + "\r\n";
  out += "Cache-Control: no-store\r\nConnection: close\r\n";
  out += extraHeaders;
  out += "\r\n";
  out += body;
  return out;
}

const char *statusText(int status) {
  switch (status) {
    case 200: return "OK";
    case 204: return "No Content";
    case 400: return "Bad Request";
    case 404: return "Not Found";
    case 405: return "Method Not Allowed";
    case 413: return "Payload Too Large";
    case 431: return "Request Header Fields Too Large";
    case 500: return "Internal Server Error";
    case 503: return "Service Unavailable";
    default: return "Unknown";
  }
}

const char *mimeType(const std::string &path) {
  if (endsWith(path, ".html")) return "text/html; charset=utf-8";
  if (endsWith(path, ".js")) return "text/javascript; charset=utf-8";
  if (endsWith(path, ".css")) return "text/css; charset=utf-8";
  if (endsWith(path, ".json")) return "application/json";
  if (endsWith(path, ".svg")) return "image/svg+xml";
  if (endsWith(path, ".png")) return "image/png";
  if (endsWith(path, ".ico")) return "image/x-icon";
  return "application/octet-stream";
}

}  // namespace eos
