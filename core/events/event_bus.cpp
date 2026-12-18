#include "screw/core/event_bus.h"

#include <algorithm>
#include <exception>

#include "screw/core/logger.h"

namespace screw::core {

EventBus::SubscriptionId EventBus::subscribe(std::string pattern, Handler handler) {
  std::lock_guard<std::mutex> lock(mutex_);
  const SubscriptionId id = nextId_++;
  subscriptions_.push_back({id, std::move(pattern), std::move(handler)});
  return id;
}

bool EventBus::unsubscribe(SubscriptionId id) {
  std::lock_guard<std::mutex> lock(mutex_);
  const auto it = std::find_if(subscriptions_.begin(), subscriptions_.end(),
                               [id](const Subscription& s) { return s.id == id; });
  if (it == subscriptions_.end()) return false;
  subscriptions_.erase(it);
  return true;
}

std::size_t EventBus::publish(const Event& event) {
  std::vector<Handler> targets;
  {
    std::lock_guard<std::mutex> lock(mutex_);
    for (const Subscription& s : subscriptions_) {
      if (matches(s.pattern, event.topic)) targets.push_back(s.handler);
    }
  }
  for (const Handler& handler : targets) {
    try {
      handler(event);
    } catch (const std::exception& e) {
      SCREW_LOG_ERROR("events", "handler for '" << event.topic << "' threw: " << e.what());
    } catch (...) {
      SCREW_LOG_ERROR("events", "handler for '" << event.topic << "' threw a non-standard exception");
    }
  }
  return targets.size();
}

std::size_t EventBus::publish(std::string topic, std::map<std::string, std::string> data) {
  Event event;
  event.topic = std::move(topic);
  event.data = std::move(data);
  return publish(event);
}

std::size_t EventBus::subscriptionCount() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return subscriptions_.size();
}

bool EventBus::matches(std::string_view pattern, std::string_view topic) noexcept {
  if (pattern == "*") return true;
  if (pattern.size() >= 2 && pattern.substr(pattern.size() - 2) == ".*") {
    const std::string_view prefix = pattern.substr(0, pattern.size() - 1);  // keeps the dot
    return topic.size() > prefix.size() && topic.substr(0, prefix.size()) == prefix;
  }
  return pattern == topic;
}

}  // namespace screw::core
