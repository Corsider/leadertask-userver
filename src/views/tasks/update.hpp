#pragma once

#include <userver/server/handlers/http_handler_json_base.hpp>

#include <repositories/goals_repository.hpp>
#include <repositories/tasks_repository.hpp>
#include <repositories/goals_repository_component.hpp>
#include <repositories/tasks_repository_component.hpp>
#include <events/event_publisher.hpp>
#include <memory>

namespace jwt_auth::tasks {

class UpdateTaskStatus final
    : public userver::server::handlers::HttpHandlerJsonBase {
 public:
  static constexpr std::string_view kName = "handler-goals-update-task-status";

  UpdateTaskStatus(const userver::components::ComponentConfig& config,
                   const userver::components::ComponentContext& context);

  userver::formats::json::Value HandleRequestJsonThrow(
      const userver::server::http::HttpRequest& request,
      const userver::formats::json::Value& request_body,
      userver::server::request::RequestContext& request_context) const override;

 private:
  jwt_auth::repositories::GoalsRepository& goals_storage_;
  jwt_auth::repositories::TasksRepository& tasks_storage_;
  std::shared_ptr<jwt_auth::events::EventPublisher> event_publisher_;
};

}  // namespace jwt_auth::tasks