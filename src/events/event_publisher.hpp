#pragma once

#include <memory>
#include <events/events.hpp>

namespace jwt_auth::events {

class EventPublisher {
 public:
  EventPublisher();
  ~EventPublisher();

  void PublishGoalCreated(const GoalCreatedEvent& event);
  void PublishTaskStatusUpdated(const TaskStatusUpdatedEvent& event);

 private:
  struct Impl;
  std::unique_ptr<Impl> impl_;

  void PublishMessage(const std::string& event_type,
                     const std::string& json_payload);
};

}  // namespace jwt_auth::events
