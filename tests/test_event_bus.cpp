#include <atomic>
#include <stdexcept>
#include <thread>

#include "screw/core/event_bus.h"
#include "screw/core/logger.h"
#include "test_framework.h"

using namespace screw::core;

SCREW_TEST(matches_exactWildcardAndPrefixPatterns) {
  CHECK(EventBus::matches("fs.created", "fs.created"));
  CHECK(!EventBus::matches("fs.created", "fs.deleted"));
  CHECK(EventBus::matches("*", "anything.at.all"));
  CHECK(EventBus::matches("fs.*", "fs.created"));
  CHECK(EventBus::matches("fs.*", "fs.a.b"));
  CHECK(!EventBus::matches("fs.*", "fs"));        // the dot is required
  CHECK(!EventBus::matches("fs.*", "fsx.created"));
  CHECK(!EventBus::matches("fs.*", "service.fs.created"));
  CHECK(!EventBus::matches("", "fs.created"));
}

SCREW_TEST(publish_deliversPayloadToMatchingSubscribersOnly) {
  EventBus bus;
  int created = 0, anyFs = 0, all = 0;
  std::string lastPath;
  bus.subscribe("fs.created", [&](const Event& e) {
    ++created;
    lastPath = e.data.at("path");
  });
  bus.subscribe("fs.*", [&](const Event&) { ++anyFs; });
  bus.subscribe("*", [&](const Event&) { ++all; });

  CHECK_EQ(bus.publish("fs.created", {{"path", "/tmp/x"}}), static_cast<std::size_t>(3));
  CHECK_EQ(bus.publish("fs.deleted"), static_cast<std::size_t>(2));
  CHECK_EQ(bus.publish("service.started"), static_cast<std::size_t>(1));
  CHECK_EQ(bus.publish("nobody.listens.to.nothing"), static_cast<std::size_t>(1));  // only "*"

  CHECK_EQ(created, 1);
  CHECK_EQ(anyFs, 2);
  CHECK_EQ(all, 4);
  CHECK_EQ(lastPath, std::string("/tmp/x"));
}

SCREW_TEST(unsubscribe_stopsDeliveryAndReportsUnknownIds) {
  EventBus bus;
  int calls = 0;
  const auto id = bus.subscribe("a.b", [&](const Event&) { ++calls; });
  CHECK_EQ(bus.subscriptionCount(), static_cast<std::size_t>(1));
  bus.publish("a.b");
  CHECK(bus.unsubscribe(id));
  CHECK(!bus.unsubscribe(id));
  CHECK(!bus.unsubscribe(9999));
  bus.publish("a.b");
  CHECK_EQ(calls, 1);
  CHECK_EQ(bus.subscriptionCount(), static_cast<std::size_t>(0));
}

SCREW_TEST(handler_mayUnsubscribeItselfAndPublishNestedEvents) {
  EventBus bus;
  int onceCalls = 0, nestedSeen = 0;
  EventBus::SubscriptionId onceId = 0;
  onceId = bus.subscribe("trigger", [&](const Event&) {
    ++onceCalls;
    bus.unsubscribe(onceId);
    bus.publish("nested");  // would deadlock if the bus held its lock during dispatch
  });
  bus.subscribe("nested", [&](const Event&) { ++nestedSeen; });

  bus.publish("trigger");
  bus.publish("trigger");
  CHECK_EQ(onceCalls, 1);
  CHECK_EQ(nestedSeen, 1);
}

SCREW_TEST(throwingHandler_doesNotBlockOthers) {
  EventBus bus;
  Logger::instance().setConsoleEnabled(false);  // keep the expected error out of test output
  int after = 0;
  bus.subscribe("x", [](const Event&) { throw std::runtime_error("boom"); });
  bus.subscribe("x", [&](const Event&) { ++after; });
  CHECK_EQ(bus.publish("x"), static_cast<std::size_t>(2));
  CHECK_EQ(after, 1);
  Logger::instance().setConsoleEnabled(true);
}

SCREW_TEST(bus_isThreadSafe) {
  EventBus bus;
  std::atomic<int> received{0};
  bus.subscribe("load.*", [&](const Event&) { ++received; });

  std::vector<std::thread> threads;
  for (int t = 0; t < 4; ++t) {
    threads.emplace_back([&bus] {
      for (int i = 0; i < 250; ++i) {
        const auto id = bus.subscribe("noise", [](const Event&) {});
        bus.publish("load.tick");
        bus.unsubscribe(id);
      }
    });
  }
  for (auto& th : threads) th.join();
  CHECK_EQ(received.load(), 1000);
  CHECK_EQ(bus.subscriptionCount(), static_cast<std::size_t>(1));
}
