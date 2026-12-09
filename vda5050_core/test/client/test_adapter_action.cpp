/*
 * Copyright (C) 2026 ROS-Industrial Consortium Asia Pacific
 * Advanced Remanufacturing and Technology Centre
 * A*STAR Research Entities (Co. Registration No. 199702110H)
 *
 * Licensed under the Apache License, Version 2.0 (the "License");
 * you may not use this file except in compliance with the License.
 * You may obtain a copy of the License at
 *
 *      http://www.apache.org/licenses/LICENSE-2.0
 *
 * Unless required by applicable law or agreed to in writing, software
 * distributed under the License is distributed on an "AS IS" BASIS,
 * WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or implied.
 * See the License for the specific language governing permissions and
 * limitations under the License.
 */

#include <gmock/gmock.h>

#include <algorithm>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "adapter_test_fixture.hpp"

class AdapterActionTest : public AdapterTest
{
protected:
  // Sends a factsheetRequest and returns the factsheet the adapter publishes.
  Factsheet request_factsheet()
  {
    InstantActions actions;
    actions.actions.push_back(
      make_action("factsheet_request_1", "factsheetRequest"));

    inject_message(
      fmt::format("{}/instantActions", protocol_adapter->get_topic_prefix()),
      nlohmann::json(actions).dump());

    const std::string factsheet_topic =
      fmt::format("{}/factsheet", protocol_adapter->get_topic_prefix());

    std::string factsheet_message;
    wait_until([&] {
      std::lock_guard<std::mutex> lock(publish_mutex);
      for (const auto& message : published)
      {
        if (message.topic == factsheet_topic)
        {
          factsheet_message = message.message;
          return true;
        }
      }
      return false;
    });

    return nlohmann::json::parse(factsheet_message).get<Factsheet>();
  }

  static std::vector<AGVAction>::const_iterator find_action(
    const std::vector<AGVAction>& agv_actions, const std::string& action_type)
  {
    return std::find_if(
      agv_actions.begin(), agv_actions.end(), [&](const AGVAction& action) {
        return action.action_type == action_type;
      });
  }
};

TEST_F(AdapterActionTest, InstantActionDispatches)
{
  std::atomic_bool called = false;

  adapter->on_action(
    [&](ActionRequest request, std::shared_ptr<ActionExecution> /*execution*/) {
      called = true;

      EXPECT_EQ(request.action_id(), "action_1");
      EXPECT_EQ(request.action_type(), "customAction");
    });

  adapter->start();

  InstantActions actions;
  actions.actions.push_back(make_action("action_1", "customAction"));

  inject_message(
    fmt::format("{}/instantActions", protocol_adapter->get_topic_prefix()),
    nlohmann::json(actions).dump());

  ASSERT_TRUE(wait_until([&] { return called.load(); }));

  adapter->stop();
}

TEST_F(AdapterActionTest, MultipleActionsProcessedInOrder)
{
  std::mutex mutex;
  std::vector<std::string> ids;

  adapter->on_action(
    [&](ActionRequest request, std::shared_ptr<ActionExecution> execution) {
      std::lock_guard<std::mutex> lock(mutex);
      ids.push_back(request.action_id());
      execution->finished();
    });

  adapter->start();

  InstantActions actions;

  actions.actions.push_back(make_action("action_1", "customAction"));
  actions.actions.push_back(make_action("action_2", "customAction"));
  actions.actions.push_back(make_action("action_3", "customAction"));

  inject_message(
    fmt::format("{}/instantActions", protocol_adapter->get_topic_prefix()),
    nlohmann::json(actions).dump());

  ASSERT_TRUE(wait_until([&] {
    std::lock_guard<std::mutex> lock(mutex);
    return ids.size() == 3;
  }));

  std::lock_guard<std::mutex> lock(mutex);
  EXPECT_THAT(ids, testing::ElementsAre("action_1", "action_2", "action_3"));

  adapter->stop();
}

TEST_F(AdapterActionTest, StartsRunning)
{
  adapter->on_action([&](
                       ActionRequest /*request*/,
                       std::shared_ptr<ActionExecution> /*execution*/) {});

  adapter->start();

  InstantActions actions;
  actions.actions.push_back(make_action("action_1", "customAction"));

  inject_message(
    fmt::format("{}/instantActions", protocol_adapter->get_topic_prefix()),
    nlohmann::json(actions).dump());

  ASSERT_TRUE(wait_publish(2));

  State state;
  {
    std::lock_guard<std::mutex> lock(publish_mutex);
    state = nlohmann::json::parse(published.back().message).get<State>();
  }

  ASSERT_EQ(state.action_states.size(), 1);

  EXPECT_EQ(state.action_states.front().action_status, ActionStatus::RUNNING);

  adapter->stop();
}

TEST_F(AdapterActionTest, FinishedUpdatesState)
{
  adapter->on_action(
    [&](ActionRequest /*request*/, std::shared_ptr<ActionExecution> execution) {
      execution->finished();
    });

  adapter->start();

  InstantActions actions;
  actions.actions.push_back(make_action("action_1", "customAction"));

  inject_message(
    fmt::format("{}/instantActions", protocol_adapter->get_topic_prefix()),
    nlohmann::json(actions).dump());

  ASSERT_TRUE(wait_until([&] {
    std::lock_guard<std::mutex> lock(publish_mutex);
    if (published.empty()) return false;
    try
    {
      auto state = nlohmann::json::parse(published.back().message).get<State>();
      return !state.action_states.empty() &&
             state.action_states.front().action_status ==
               ActionStatus::FINISHED;
    }
    catch (...)
    {
      return false;
    }
  }));
  State state;
  {
    std::lock_guard<std::mutex> lock(publish_mutex);
    state = nlohmann::json::parse(published.back().message).get<State>();
  }

  ASSERT_EQ(state.action_states.size(), 1);

  EXPECT_EQ(state.action_states.front().action_status, ActionStatus::FINISHED);

  adapter->stop();
}

TEST_F(AdapterActionTest, FailedUpdatesState)
{
  adapter->on_action(
    [&](ActionRequest /*request*/, std::shared_ptr<ActionExecution> execution) {
      execution->failed("failed");
    });

  adapter->start();

  InstantActions actions;
  actions.actions.push_back(make_action("action_1", "customAction"));

  inject_message(
    fmt::format("{}/instantActions", protocol_adapter->get_topic_prefix()),
    nlohmann::json(actions).dump());

  ASSERT_TRUE(wait_until([&] {
    std::lock_guard<std::mutex> lock(publish_mutex);
    if (published.empty()) return false;
    try
    {
      auto state = nlohmann::json::parse(published.back().message).get<State>();
      return !state.action_states.empty() &&
             state.action_states.front().action_status == ActionStatus::FAILED;
    }
    catch (...)
    {
      return false;
    }
  }));

  State state;
  {
    std::lock_guard<std::mutex> lock(publish_mutex);
    state = nlohmann::json::parse(published.back().message).get<State>();
  }

  ASSERT_EQ(state.action_states.size(), 1);

  EXPECT_EQ(state.action_states.front().action_status, ActionStatus::FAILED);
  EXPECT_EQ(state.action_states.front().result_description, "failed");

  adapter->stop();
}

TEST_F(AdapterActionTest, CallbackExceptionHandled)
{
  adapter->on_action([&](ActionRequest, std::shared_ptr<ActionExecution>) {
    throw std::runtime_error("boom");
  });

  adapter->start();

  InstantActions actions;
  actions.actions.push_back(make_action("action_1", "customAction"));

  inject_message(
    fmt::format("{}/instantActions", protocol_adapter->get_topic_prefix()),
    nlohmann::json(actions).dump());

  std::this_thread::sleep_for(std::chrono::milliseconds(50));

  SUCCEED();

  adapter->stop();
}

TEST_F(AdapterActionTest, DefaultFactsheetDeclaresBuiltInInstantActions)
{
  adapter->start();

  const auto factsheet = request_factsheet();

  adapter->stop();

  const auto& agv_actions = factsheet.protocol_features.agv_actions;

  for (const std::string action_type : {"factsheetRequest", "stateRequest"})
  {
    auto action = find_action(agv_actions, action_type);
    ASSERT_NE(action, agv_actions.end()) << action_type << " is not declared";
    EXPECT_THAT(action->action_scopes, ElementsAre(ActionScope::INSTANT));
  }

  // No on_localize() handler is registered, so initPosition would always fail.
  EXPECT_TRUE(find_action(agv_actions, "initPosition") == agv_actions.end())
    << "initPosition is declared without an on_localize() handler";
}

TEST_F(AdapterActionTest, FactsheetDeclaresInitPositionWithLocalizeHandler)
{
  adapter->on_localize([](
                         LocalizationRequest /*request*/,
                         std::shared_ptr<ActionExecution> /*execution*/) {});

  adapter->start();

  const auto factsheet = request_factsheet();

  adapter->stop();

  const auto& agv_actions = factsheet.protocol_features.agv_actions;

  auto init_position = find_action(agv_actions, "initPosition");
  ASSERT_NE(init_position, agv_actions.end());
  EXPECT_THAT(init_position->action_scopes, ElementsAre(ActionScope::INSTANT));
  ASSERT_TRUE(init_position->action_parameters.has_value());

  std::vector<std::string> keys;
  for (const auto& parameter : init_position->action_parameters.value())
  {
    keys.push_back(parameter.key);
    EXPECT_EQ(parameter.is_optional, false) << parameter.key;
  }
  EXPECT_THAT(
    keys, UnorderedElementsAre("x", "y", "theta", "mapId", "lastNodeId"));
}

TEST_F(AdapterActionTest, CustomFactsheetGetsBuiltInInstantActions)
{
  AGVAction pick;
  pick.action_type = "pick";
  pick.action_scopes = {ActionScope::NODE};

  AGVAction state_request;
  state_request.action_type = "stateRequest";
  state_request.action_scopes = {ActionScope::INSTANT};
  state_request.action_description = "Declared by the integrator.";

  Factsheet custom_factsheet;
  custom_factsheet.type_specification.series_name = "Custom AMR";
  custom_factsheet.protocol_features.agv_actions = {pick, state_request};

  adapter->on_localize([](
                         LocalizationRequest /*request*/,
                         std::shared_ptr<ActionExecution> /*execution*/) {});
  adapter->set_factsheet(custom_factsheet);

  adapter->start();

  const auto factsheet = request_factsheet();

  adapter->stop();

  EXPECT_EQ(factsheet.type_specification.series_name, "Custom AMR");

  const auto& agv_actions = factsheet.protocol_features.agv_actions;

  std::vector<std::string> action_types;
  for (const auto& action : agv_actions)
  {
    action_types.push_back(action.action_type);
  }
  EXPECT_THAT(
    action_types,
    UnorderedElementsAre(
      "pick", "stateRequest", "factsheetRequest", "initPosition"));

  // An action the factsheet already declares is kept as it is.
  auto declared_state_request = find_action(agv_actions, "stateRequest");
  ASSERT_NE(declared_state_request, agv_actions.end());
  EXPECT_EQ(
    declared_state_request->action_description,
    std::optional<std::string>("Declared by the integrator."));
}
