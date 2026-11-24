#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <map>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace screw::core {

/// A message published on the EventBus.
///
/// Topics are dot-separated lower-case names such as "fs.created" or
/// "service.state_changed". Payload values are strings; producers document
/// their keys.
struct Event {
  std::string topic;
  std::map<std::string, std::string> data;
  std::chrono::system_clock::time_point time = std::chrono::system_clock::now();
};

/// Thread-safe, synchronous publish/subscribe bus (the "system event bus").
///
/// Subscription patterns:
///   "fs.created"  exact topic
///   "fs.*"        any topic starting with "fs." (e.g. "fs.created", "fs.a.b")
///   "*"           every topic
///
/// Handlers run on the publishing thread, outside the bus's internal lock, so
/// a handler may publish, subscribe or unsubscribe. A handler unsubscribed
/// while a publish is already in flight may still receive that one event.
/// A handler that throws is logged and does not prevent other handlers from
/// running.
class EventBus {
 public:
  using Handler = std::function<void(const Event&)>;
  using SubscriptionId = std::uint64_t;

  /// Registers `handler` for `pattern`. Returns an id for unsubscribe().
  SubscriptionId subscribe(std::string pattern, Handler handler);

  /// Removes a subscription. Returns false if the id is unknown.
  bool unsubscribe(SubscriptionId id);

  /// Delivers `event` to all matching handlers. Returns how many were invoked.
  std::size_t publish(const Event& event);

  /// Convenience overload building the Event.
  std::size_t publish(std::string topic, std::map<std::string, std::string> data = {});

  /// Number of active subscriptions.
  std::size_t subscriptionCount() const;

  /// True if `pattern` matches `topic` (see class comment).
  static bool matches(std::string_view pattern, std::string_view topic) noexcept;

 private:
  struct Subscription {
    SubscriptionId id;
    std::string pattern;
    Handler handler;
  };

  mutable std::mutex mutex_;
  SubscriptionId nextId_ = 1;
  std::vector<Subscription> subscriptions_;
};

}  // namespace screw::core
