#include "schema/database_migrations.hpp"

#include <algorithm>

namespace lazycode::schema::database_migrations {
namespace {

const std::vector<Migration> &registry() {
  static const std::vector<Migration> migrations = {
      Migration{
          "20260127222353_familiar_lady_ursula",
          true,
          {
              R"LCMIG(
        CREATE TABLE `project` (
          `id` text PRIMARY KEY,
          `worktree` text NOT NULL,
          `vcs` text,
          `name` text,
          `icon_url` text,
          `icon_color` text,
          `time_created` integer NOT NULL,
          `time_updated` integer NOT NULL,
          `time_initialized` integer,
          `sandboxes` text NOT NULL
        );
      )LCMIG",
              R"LCMIG(
        CREATE TABLE `message` (
          `id` text PRIMARY KEY,
          `session_id` text NOT NULL,
          `time_created` integer NOT NULL,
          `time_updated` integer NOT NULL,
          `data` text NOT NULL,
          CONSTRAINT `fk_message_session_id_session_id_fk` FOREIGN KEY (`session_id`) REFERENCES `session`(`id`) ON DELETE CASCADE
        );
      )LCMIG",
              R"LCMIG(
        CREATE TABLE `part` (
          `id` text PRIMARY KEY,
          `message_id` text NOT NULL,
          `session_id` text NOT NULL,
          `time_created` integer NOT NULL,
          `time_updated` integer NOT NULL,
          `data` text NOT NULL,
          CONSTRAINT `fk_part_message_id_message_id_fk` FOREIGN KEY (`message_id`) REFERENCES `message`(`id`) ON DELETE CASCADE
        );
      )LCMIG",
              R"LCMIG(
        CREATE TABLE `permission` (
          `project_id` text PRIMARY KEY,
          `time_created` integer NOT NULL,
          `time_updated` integer NOT NULL,
          `data` text NOT NULL,
          CONSTRAINT `fk_permission_project_id_project_id_fk` FOREIGN KEY (`project_id`) REFERENCES `project`(`id`) ON DELETE CASCADE
        );
      )LCMIG",
              R"LCMIG(
        CREATE TABLE `session` (
          `id` text PRIMARY KEY,
          `project_id` text NOT NULL,
          `parent_id` text,
          `slug` text NOT NULL,
          `directory` text NOT NULL,
          `title` text NOT NULL,
          `version` text NOT NULL,
          `share_url` text,
          `summary_additions` integer,
          `summary_deletions` integer,
          `summary_files` integer,
          `summary_diffs` text,
          `revert` text,
          `permission` text,
          `time_created` integer NOT NULL,
          `time_updated` integer NOT NULL,
          `time_compacting` integer,
          `time_archived` integer,
          CONSTRAINT `fk_session_project_id_project_id_fk` FOREIGN KEY (`project_id`) REFERENCES `project`(`id`) ON DELETE CASCADE
        );
      )LCMIG",
              R"LCMIG(
        CREATE TABLE `todo` (
          `session_id` text NOT NULL,
          `content` text NOT NULL,
          `status` text NOT NULL,
          `priority` text NOT NULL,
          `position` integer NOT NULL,
          `time_created` integer NOT NULL,
          `time_updated` integer NOT NULL,
          CONSTRAINT `todo_pk` PRIMARY KEY(`session_id`, `position`),
          CONSTRAINT `fk_todo_session_id_session_id_fk` FOREIGN KEY (`session_id`) REFERENCES `session`(`id`) ON DELETE CASCADE
        );
      )LCMIG",
              R"LCMIG(
        CREATE TABLE `session_share` (
          `session_id` text PRIMARY KEY,
          `id` text NOT NULL,
          `secret` text NOT NULL,
          `url` text NOT NULL,
          `time_created` integer NOT NULL,
          `time_updated` integer NOT NULL,
          CONSTRAINT `fk_session_share_session_id_session_id_fk` FOREIGN KEY (`session_id`) REFERENCES `session`(`id`) ON DELETE CASCADE
        );
      )LCMIG",
              R"LCMIG(CREATE INDEX `message_session_idx` ON `message` (`session_id`);)LCMIG",
              R"LCMIG(CREATE INDEX `part_message_idx` ON `part` (`message_id`);)LCMIG",
              R"LCMIG(CREATE INDEX `part_session_idx` ON `part` (`session_id`);)LCMIG",
              R"LCMIG(CREATE INDEX `session_project_idx` ON `session` (`project_id`);)LCMIG",
              R"LCMIG(CREATE INDEX `session_parent_idx` ON `session` (`parent_id`);)LCMIG",
              R"LCMIG(CREATE INDEX `todo_session_idx` ON `todo` (`session_id`);)LCMIG",
          },
      },
      Migration{
          "20260211171708_add_project_commands",
          true,
          {
              R"LCMIG(ALTER TABLE `project` ADD `commands` text;)LCMIG",
          },
      },
      Migration{
          "20260213144116_wakeful_the_professor",
          true,
          {
              R"LCMIG(
        CREATE TABLE `control_account` (
          `email` text NOT NULL,
          `url` text NOT NULL,
          `access_token` text NOT NULL,
          `refresh_token` text NOT NULL,
          `token_expiry` integer,
          `active` integer NOT NULL,
          `time_created` integer NOT NULL,
          `time_updated` integer NOT NULL,
          CONSTRAINT `control_account_pk` PRIMARY KEY(`email`, `url`)
        );
      )LCMIG",
          },
      },
      Migration{
          "20260225215848_workspace",
          true,
          {
              R"LCMIG(
        CREATE TABLE `workspace` (
          `id` text PRIMARY KEY,
          `branch` text,
          `project_id` text NOT NULL,
          `config` text NOT NULL,
          CONSTRAINT `fk_workspace_project_id_project_id_fk` FOREIGN KEY (`project_id`) REFERENCES `project`(`id`) ON DELETE CASCADE
        );
      )LCMIG",
          },
      },
      Migration{
          "20260227213759_add_session_workspace_id",
          true,
          {
              R"LCMIG(ALTER TABLE `session` ADD `workspace_id` text;)LCMIG",
              R"LCMIG(CREATE INDEX `session_workspace_idx` ON `session` (`workspace_id`);)LCMIG",
          },
      },
      Migration{
          "20260228203230_blue_harpoon",
          true,
          {
              R"LCMIG(
        CREATE TABLE `account` (
          `id` text PRIMARY KEY,
          `email` text NOT NULL,
          `url` text NOT NULL,
          `access_token` text NOT NULL,
          `refresh_token` text NOT NULL,
          `token_expiry` integer,
          `selected_org_id` text,
          `time_created` integer NOT NULL,
          `time_updated` integer NOT NULL
        );
      )LCMIG",
              R"LCMIG(
        CREATE TABLE `account_state` (
          `id` integer PRIMARY KEY NOT NULL,
          `active_account_id` text,
          FOREIGN KEY (`active_account_id`) REFERENCES `account`(`id`) ON UPDATE no action ON DELETE set null
        );
      )LCMIG",
          },
      },
      Migration{
          "20260303231226_add_workspace_fields",
          true,
          {
              R"LCMIG(ALTER TABLE `workspace` ADD `type` text NOT NULL;)LCMIG",
              R"LCMIG(ALTER TABLE `workspace` ADD `name` text;)LCMIG",
              R"LCMIG(ALTER TABLE `workspace` ADD `directory` text;)LCMIG",
              R"LCMIG(ALTER TABLE `workspace` ADD `extra` text;)LCMIG",
              R"LCMIG(ALTER TABLE `workspace` DROP COLUMN `config`;)LCMIG",
          },
      },
      Migration{
          "20260309230000_move_org_to_state",
          true,
          {
              R"LCMIG(ALTER TABLE `account_state` ADD `active_org_id` text;)LCMIG",
              R"LCMIG(UPDATE `account_state` SET `active_org_id` = (SELECT `selected_org_id` FROM `account` WHERE `account`.`id` = `account_state`.`active_account_id`);)LCMIG",
              R"LCMIG(ALTER TABLE `account` DROP COLUMN `selected_org_id`;)LCMIG",
          },
      },
      Migration{
          "20260312043431_session_message_cursor",
          true,
          {
              R"LCMIG(DROP INDEX IF EXISTS `message_session_idx`;)LCMIG",
              R"LCMIG(DROP INDEX IF EXISTS `part_message_idx`;)LCMIG",
              R"LCMIG(CREATE INDEX `message_session_time_created_id_idx` ON `message` (`session_id`,`time_created`,`id`);)LCMIG",
              R"LCMIG(CREATE INDEX `part_message_id_id_idx` ON `part` (`message_id`,`id`);)LCMIG",
          },
      },
      Migration{
          "20260323234822_events",
          true,
          {
              R"LCMIG(
        CREATE TABLE `event_sequence` (
          `aggregate_id` text PRIMARY KEY,
          `seq` integer NOT NULL
        );
      )LCMIG",
              R"LCMIG(
        CREATE TABLE `event` (
          `id` text PRIMARY KEY,
          `aggregate_id` text NOT NULL,
          `seq` integer NOT NULL,
          `type` text NOT NULL,
          `data` text NOT NULL,
          CONSTRAINT `fk_event_aggregate_id_event_sequence_aggregate_id_fk` FOREIGN KEY (`aggregate_id`) REFERENCES `event_sequence`(`aggregate_id`) ON DELETE CASCADE
        );
      )LCMIG",
          },
      },
      Migration{
          "20260413175956_chief_energizer",
          true,
          {
              R"LCMIG(
        CREATE TABLE `session_entry` (
          `id` text PRIMARY KEY,
          `session_id` text NOT NULL,
          `type` text NOT NULL,
          `time_created` integer NOT NULL,
          `time_updated` integer NOT NULL,
          `data` text NOT NULL,
          CONSTRAINT `fk_session_entry_session_id_session_id_fk` FOREIGN KEY (`session_id`) REFERENCES `session`(`id`) ON DELETE CASCADE
        );
      )LCMIG",
              R"LCMIG(CREATE INDEX `session_entry_session_idx` ON `session_entry` (`session_id`);)LCMIG",
              R"LCMIG(CREATE INDEX `session_entry_session_type_idx` ON `session_entry` (`session_id`,`type`);)LCMIG",
              R"LCMIG(CREATE INDEX `session_entry_time_created_idx` ON `session_entry` (`time_created`);)LCMIG",
          },
      },
      Migration{
          "20260423070820_add_icon_url_override",
          true,
          {
              R"LCMIG(
        ALTER TABLE `project` ADD `icon_url_override` text;
        UPDATE `project` SET `icon_url_override` = `icon_url` WHERE `icon_url` IS NOT NULL;
      )LCMIG",
          },
      },
      Migration{
          "20260427172553_slow_nightmare",
          true,
          {
              R"LCMIG(
        CREATE TABLE `session_message` (
          `id` text PRIMARY KEY,
          `session_id` text NOT NULL,
          `type` text NOT NULL,
          `time_created` integer NOT NULL,
          `time_updated` integer NOT NULL,
          `data` text NOT NULL,
          CONSTRAINT `fk_session_message_session_id_session_id_fk` FOREIGN KEY (`session_id`) REFERENCES `session`(`id`) ON DELETE CASCADE
        );
      )LCMIG",
              R"LCMIG(DROP INDEX IF EXISTS `session_entry_session_idx`;)LCMIG",
              R"LCMIG(DROP INDEX IF EXISTS `session_entry_session_type_idx`;)LCMIG",
              R"LCMIG(DROP INDEX IF EXISTS `session_entry_time_created_idx`;)LCMIG",
              R"LCMIG(CREATE INDEX `session_message_session_idx` ON `session_message` (`session_id`);)LCMIG",
              R"LCMIG(CREATE INDEX `session_message_session_type_idx` ON `session_message` (`session_id`,`type`);)LCMIG",
              R"LCMIG(CREATE INDEX `session_message_time_created_idx` ON `session_message` (`time_created`);)LCMIG",
              R"LCMIG(DROP TABLE `session_entry`;)LCMIG",
          },
      },
      Migration{
          "20260428004200_add_session_path",
          true,
          {
              R"LCMIG(ALTER TABLE `session` ADD `path` text;)LCMIG",
          },
      },
      Migration{
          "20260501142318_next_venus",
          true,
          {
              R"LCMIG(ALTER TABLE `session` ADD `agent` text;)LCMIG",
              R"LCMIG(ALTER TABLE `session` ADD `model` text;)LCMIG",
          },
      },
      Migration{
          "20260504145000_add_sync_owner",
          true,
          {
              R"LCMIG(ALTER TABLE `event_sequence` ADD `owner_id` text;)LCMIG",
          },
      },
      Migration{
          "20260507164347_add_workspace_time",
          true,
          {
              R"LCMIG(ALTER TABLE `workspace` ADD `time_used` integer NOT NULL DEFAULT 0;)LCMIG",
          },
      },
      Migration{
          "20260510033149_session_usage",
          true,
          {
              R"LCMIG(ALTER TABLE `session` ADD `cost` real DEFAULT 0 NOT NULL;)LCMIG",
              R"LCMIG(ALTER TABLE `session` ADD `tokens_input` integer DEFAULT 0 NOT NULL;)LCMIG",
              R"LCMIG(ALTER TABLE `session` ADD `tokens_output` integer DEFAULT 0 NOT NULL;)LCMIG",
              R"LCMIG(ALTER TABLE `session` ADD `tokens_reasoning` integer DEFAULT 0 NOT NULL;)LCMIG",
              R"LCMIG(ALTER TABLE `session` ADD `tokens_cache_read` integer DEFAULT 0 NOT NULL;)LCMIG",
              R"LCMIG(ALTER TABLE `session` ADD `tokens_cache_write` integer DEFAULT 0 NOT NULL;)LCMIG",
              R"LCMIG(
        UPDATE session
        SET
          cost = coalesce((
            SELECT sum(coalesce(json_extract(message.data, '$.cost'), 0))
            FROM message
            WHERE message.session_id = session.id
              AND json_extract(message.data, '$.role') = 'assistant'
          ), 0),
          tokens_input = coalesce((
            SELECT sum(coalesce(json_extract(message.data, '$.tokens.input'), 0))
            FROM message
            WHERE message.session_id = session.id
              AND json_extract(message.data, '$.role') = 'assistant'
          ), 0),
          tokens_output = coalesce((
            SELECT sum(coalesce(json_extract(message.data, '$.tokens.output'), 0))
            FROM message
            WHERE message.session_id = session.id
              AND json_extract(message.data, '$.role') = 'assistant'
          ), 0),
          tokens_reasoning = coalesce((
            SELECT sum(coalesce(json_extract(message.data, '$.tokens.reasoning'), 0))
            FROM message
            WHERE message.session_id = session.id
              AND json_extract(message.data, '$.role') = 'assistant'
          ), 0),
          tokens_cache_read = coalesce((
            SELECT sum(coalesce(json_extract(message.data, '$.tokens.cache.read'), 0))
            FROM message
            WHERE message.session_id = session.id
              AND json_extract(message.data, '$.role') = 'assistant'
          ), 0),
          tokens_cache_write = coalesce((
            SELECT sum(coalesce(json_extract(message.data, '$.tokens.cache.write'), 0))
            FROM message
            WHERE message.session_id = session.id
              AND json_extract(message.data, '$.role') = 'assistant'
          ), 0)
      )LCMIG",
          },
      },
      Migration{
          "20260511000411_data_migration_state",
          true,
          {
              R"LCMIG(
        CREATE TABLE `data_migration` (
          `name` text PRIMARY KEY,
          `time_completed` integer NOT NULL
        );
      )LCMIG",
          },
      },
      Migration{
          "20260601010001_normalize_storage_paths",
          true,
          {
              R"LCMIG(UPDATE project SET worktree = REPLACE(worktree, char(92), '/') WHERE worktree GLOB '[A-Za-z]:' || char(92) || '*' OR worktree LIKE char(92) || char(92) || '%';)LCMIG",
              R"LCMIG(UPDATE project SET sandboxes = REPLACE(sandboxes, char(92) || char(92), '/') WHERE instr(sandboxes, char(92)) > 0 AND (worktree GLOB '[A-Za-z]:*' OR worktree LIKE '//%');)LCMIG",
              R"LCMIG(UPDATE session SET directory = REPLACE(directory, char(92), '/') WHERE directory GLOB '[A-Za-z]:' || char(92) || '*' OR directory LIKE char(92) || char(92) || '%';)LCMIG",
              R"LCMIG(UPDATE session SET path = REPLACE(path, char(92), '/') WHERE path IS NOT NULL AND instr(path, char(92)) > 0 AND (directory GLOB '[A-Za-z]:*' OR directory LIKE '//%');)LCMIG",
          },
      },
      Migration{
          "20260601202201_amazing_prowler",
          true,
          {
              R"LCMIG(DROP TABLE `permission`;)LCMIG",
          },
      },
      Migration{
          "20260602002951_lowly_union_jack",
          true,
          {
              R"LCMIG(
        CREATE TABLE `permission` (
          `id` text PRIMARY KEY,
          `project_id` text NOT NULL,
          `action` text NOT NULL,
          `resource` text NOT NULL,
          `time_created` integer NOT NULL,
          `time_updated` integer NOT NULL,
          CONSTRAINT `fk_permission_project_id_project_id_fk` FOREIGN KEY (`project_id`) REFERENCES `project`(`id`) ON DELETE CASCADE
        );
      )LCMIG",
              R"LCMIG(CREATE UNIQUE INDEX `permission_project_action_resource_idx` ON `permission` (`project_id`,`action`,`resource`);)LCMIG",
          },
      },
      Migration{
          "20260602182828_add_project_directories",
          true,
          {
              R"LCMIG(
        CREATE TABLE `project_directory` (
          `project_id` text NOT NULL,
          `directory` text NOT NULL,
          `type` text NOT NULL,
          `time_created` integer NOT NULL,
          CONSTRAINT `project_directory_pk` PRIMARY KEY(`project_id`, `directory`),
          CONSTRAINT `fk_project_directory_project_id_project_id_fk` FOREIGN KEY (`project_id`) REFERENCES `project`(`id`) ON DELETE CASCADE
        );
      )LCMIG",
          },
      },
      Migration{
          "20260603001617_session_message_projection_indexes",
          true,
          {
              R"LCMIG(DROP INDEX IF EXISTS `session_message_session_idx`;)LCMIG",
              R"LCMIG(DROP INDEX IF EXISTS `session_message_session_type_idx`;)LCMIG",
              R"LCMIG(CREATE INDEX `event_aggregate_seq_idx` ON `event` (`aggregate_id`,`seq`);)LCMIG",
              R"LCMIG(CREATE INDEX `session_message_session_time_created_id_idx` ON `session_message` (`session_id`,`time_created`,`id`);)LCMIG",
              R"LCMIG(CREATE INDEX `session_message_session_type_time_created_id_idx` ON `session_message` (`session_id`,`type`,`time_created`,`id`);)LCMIG",
          },
      },
      Migration{
          "20260603040000_session_message_projection_order",
          true,
          {
              R"LCMIG(DELETE FROM `session_message`;)LCMIG",
              R"LCMIG(ALTER TABLE `session_message` ADD COLUMN `seq` integer NOT NULL;)LCMIG",
              R"LCMIG(DROP INDEX IF EXISTS `session_message_session_type_time_created_id_idx`;)LCMIG",
              R"LCMIG(CREATE INDEX `session_message_session_seq_idx` ON `session_message` (`session_id`,`seq`);)LCMIG",
              R"LCMIG(CREATE INDEX `session_message_session_type_seq_idx` ON `session_message` (`session_id`,`type`,`seq`);)LCMIG",
          },
      },
      Migration{
          "20260603141458_session_input_inbox",
          true,
          {
              R"LCMIG(
        CREATE TABLE `session_input` (
          `seq` integer PRIMARY KEY AUTOINCREMENT,
          `id` text NOT NULL UNIQUE,
          `session_id` text NOT NULL,
          `prompt` text NOT NULL,
          `delivery` text NOT NULL,
          `promoted_seq` integer,
          `time_created` integer NOT NULL,
          CONSTRAINT `fk_session_input_session_id_session_id_fk` FOREIGN KEY (`session_id`) REFERENCES `session`(`id`) ON DELETE CASCADE
        );
      )LCMIG",
              R"LCMIG(CREATE INDEX `session_input_session_pending_seq_idx` ON `session_input` (`session_id`,`promoted_seq`,`seq`);)LCMIG",
          },
      },
      Migration{
          "20260603160727_jittery_ezekiel_stane",
          true,
          {
              R"LCMIG(DROP INDEX IF EXISTS `session_input_session_pending_seq_idx`;)LCMIG",
              R"LCMIG(CREATE INDEX IF NOT EXISTS `event_aggregate_type_seq_idx` ON `event` (`aggregate_id`,`type`,`seq`);)LCMIG",
              R"LCMIG(CREATE INDEX IF NOT EXISTS `session_input_session_pending_delivery_seq_idx` ON `session_input` (`session_id`,`promoted_seq`,`delivery`,`seq`);)LCMIG",
              R"LCMIG(CREATE INDEX IF NOT EXISTS `session_message_session_time_created_id_idx` ON `session_message` (`session_id`,`time_created`,`id`);)LCMIG",
          },
      },
      Migration{
          "20260604172448_event_sourced_session_input",
          false,
          {
              R"LCMIG(DELETE FROM `session_input`;)LCMIG",
              R"LCMIG(DELETE FROM `session_message`;)LCMIG",
              R"LCMIG(DELETE FROM `event`;)LCMIG",
              R"LCMIG(DELETE FROM `event_sequence`;)LCMIG",
              R"LCMIG(UPDATE `session` SET `workspace_id` = NULL;)LCMIG",
              R"LCMIG(DELETE FROM `workspace`;)LCMIG",
              R"LCMIG(DROP INDEX IF EXISTS `event_aggregate_seq_idx`;)LCMIG",
              R"LCMIG(CREATE UNIQUE INDEX `event_aggregate_seq_idx` ON `event` (`aggregate_id`,`seq`);)LCMIG",
              R"LCMIG(DROP INDEX IF EXISTS `session_message_session_seq_idx`;)LCMIG",
              R"LCMIG(CREATE UNIQUE INDEX `session_message_session_seq_idx` ON `session_message` (`session_id`,`seq`);)LCMIG",
              R"LCMIG(
        CREATE TABLE `__new_session_input` (
          `id` text PRIMARY KEY,
          `session_id` text NOT NULL,
          `prompt` text NOT NULL,
          `delivery` text NOT NULL,
          `admitted_seq` integer NOT NULL,
          `promoted_seq` integer,
          `time_created` integer NOT NULL,
          CONSTRAINT `fk_session_input_session_id_session_id_fk` FOREIGN KEY (`session_id`) REFERENCES `session`(`id`) ON DELETE CASCADE
        );
      )LCMIG",
              R"LCMIG(DROP TABLE `session_input`;)LCMIG",
              R"LCMIG(ALTER TABLE `__new_session_input` RENAME TO `session_input`;)LCMIG",
              R"LCMIG(CREATE INDEX `session_input_session_pending_delivery_seq_idx` ON `session_input` (`session_id`,`promoted_seq`,`delivery`,`admitted_seq`);)LCMIG",
              R"LCMIG(CREATE UNIQUE INDEX `session_input_session_admitted_seq_idx` ON `session_input` (`session_id`,`admitted_seq`);)LCMIG",
              R"LCMIG(CREATE UNIQUE INDEX `session_input_session_promoted_seq_idx` ON `session_input` (`session_id`,`promoted_seq`);)LCMIG",
          },
      },
      Migration{
          "20260605003541_add_session_context_snapshot",
          true,
          {
              R"LCMIG(
        CREATE TABLE `session_context_epoch` (
          `session_id` text PRIMARY KEY,
          `baseline` text NOT NULL,
          `snapshot` text NOT NULL,
          `baseline_seq` integer NOT NULL,
          `replacement_seq` integer,
          `revision` integer DEFAULT 0 NOT NULL,
          CONSTRAINT `fk_session_context_epoch_session_id_session_id_fk` FOREIGN KEY (`session_id`) REFERENCES `session`(`id`) ON DELETE CASCADE
        );
      )LCMIG",
          },
      },
      Migration{
          "20260605042240_add_context_epoch_agent",
          true,
          {
              R"LCMIG(ALTER TABLE `session_context_epoch` ADD `agent` text DEFAULT 'build' NOT NULL;)LCMIG",
          },
      },
      Migration{
          "20260611035744_credential",
          true,
          {
              R"LCMIG(
        CREATE TABLE `credential` (
          `id` text PRIMARY KEY,
          `connector_id` text NOT NULL,
          `method_id` text NOT NULL,
          `label` text NOT NULL,
          `value` text NOT NULL,
          `active` integer DEFAULT false NOT NULL,
          `time_created` integer NOT NULL,
          `time_updated` integer NOT NULL
        );
      )LCMIG",
              R"LCMIG(CREATE UNIQUE INDEX `credential_connector_active_idx` ON `credential` (`connector_id`) WHERE "credential"."active" = 1;)LCMIG",
          },
      },
      Migration{
          "20260611192811_lush_chimera",
          true,
          {
              R"LCMIG(DROP INDEX IF EXISTS `credential_connector_active_idx`;)LCMIG",
              R"LCMIG(DROP TABLE `credential`;)LCMIG",
              R"LCMIG(
        CREATE TABLE `credential` (
          `id` text PRIMARY KEY,
          `integration_id` text,
          `label` text NOT NULL,
          `value` text NOT NULL,
          `connector_id` text,
          `method_id` text,
          `active` integer,
          `time_created` integer NOT NULL,
          `time_updated` integer NOT NULL
        );
      )LCMIG",
          },
      },
      Migration{
          "20260612174303_project_dir_strategy",
          false,
          {
              R"LCMIG(ALTER TABLE `project_directory` ADD `strategy` text;)LCMIG",
              R"LCMIG(
        CREATE TABLE `__new_project_directory` (
          `project_id` text NOT NULL,
          `directory` text NOT NULL,
          `type` text,
          `strategy` text,
          `time_created` integer NOT NULL,
          CONSTRAINT `project_directory_pk` PRIMARY KEY(`project_id`, `directory`),
          CONSTRAINT `fk_project_directory_project_id_project_id_fk` FOREIGN KEY (`project_id`) REFERENCES `project`(`id`) ON DELETE CASCADE
        );
      )LCMIG",
              R"LCMIG(INSERT INTO `__new_project_directory`(`project_id`, `directory`, `type`, `time_created`) SELECT `project_id`, `directory`, `type`, `time_created` FROM `project_directory`;)LCMIG",
              R"LCMIG(DROP TABLE `project_directory`;)LCMIG",
              R"LCMIG(ALTER TABLE `__new_project_directory` RENAME TO `project_directory`;)LCMIG",
          },
      },
      Migration{
          "20260622142730_simplify_session_context_epoch",
          true,
          {
              R"LCMIG(ALTER TABLE `session_context_epoch` DROP COLUMN `agent`;)LCMIG",
              R"LCMIG(ALTER TABLE `session_context_epoch` DROP COLUMN `replacement_seq`;)LCMIG",
              R"LCMIG(ALTER TABLE `session_context_epoch` DROP COLUMN `revision`;)LCMIG",
          },
      },
      Migration{
          "20260622170816_reset_v2_session_state",
          true,
          {
              R"LCMIG(DELETE FROM `session_context_epoch`;)LCMIG",
              R"LCMIG(DELETE FROM `session_input`;)LCMIG",
              R"LCMIG(DELETE FROM `session_message`;)LCMIG",
              R"LCMIG(DELETE FROM `event`;)LCMIG",
              R"LCMIG(DELETE FROM `event_sequence`;)LCMIG",
          },
      },
      Migration{
          "20260622202450_simplify_session_input",
          true,
          {
              R"LCMIG(DELETE FROM `session_context_epoch`;)LCMIG",
              R"LCMIG(DELETE FROM `session_input`;)LCMIG",
              R"LCMIG(DELETE FROM `session_message`;)LCMIG",
              R"LCMIG(DELETE FROM `event`;)LCMIG",
              R"LCMIG(DELETE FROM `event_sequence`;)LCMIG",
              R"LCMIG(UPDATE `session` SET `workspace_id` = NULL WHERE `workspace_id` IS NOT NULL;)LCMIG",
              R"LCMIG(DELETE FROM `workspace`;)LCMIG",
          },
      },
      Migration{
          "20260808023530_workspace_domain",
          true,
          {
              R"LCMIG(DROP TABLE `workspace`;)LCMIG",
              R"LCMIG(
        CREATE TABLE `workspace` (
          `id` text PRIMARY KEY,
          `provider` text NOT NULL,
          `binding` text NOT NULL,
          `created_at` integer NOT NULL,
          `last_used_at` integer NOT NULL
        );
      )LCMIG",
          },
      },
      Migration{
          "20260811161259_execution_claim_attempts",
          true,
          {
              R"LCMIG(ALTER TABLE `session_v2` ADD `resume_attempts` integer DEFAULT 0 NOT NULL;)LCMIG",
          },
      },
      Migration{
          "20260812181746_session_inbox",
          true,
          {
              R"LCMIG(
        CREATE TABLE `session_inbox` (
          `id` text PRIMARY KEY,
          `session_id` text NOT NULL,
          `type` text NOT NULL,
          `payload` text NOT NULL,
          `delivery` text NOT NULL,
          `enqueued_seq` integer NOT NULL,
          `time_created` integer NOT NULL,
          CONSTRAINT `fk_session_inbox_session_id_session_v2_id_fk` FOREIGN KEY (`session_id`) REFERENCES `session_v2`(`id`) ON DELETE CASCADE
        );
      )LCMIG",
              R"LCMIG(CREATE INDEX `session_inbox_session_delivery_seq_idx` ON `session_inbox` (`session_id`,`delivery`,`enqueued_seq`);)LCMIG",
              R"LCMIG(CREATE UNIQUE INDEX `session_inbox_session_enqueued_seq_idx` ON `session_inbox` (`session_id`,`enqueued_seq`);)LCMIG",
          },
      },
      Migration{
          "20260812213948_worktree",
          true,
          {
              R"LCMIG(
        CREATE TABLE `worktree` (
          `project_id` text NOT NULL,
          `directory` text NOT NULL,
          `strategy` text,
          `time_created` integer NOT NULL,
          CONSTRAINT `worktree_pk` PRIMARY KEY(`project_id`, `directory`),
          CONSTRAINT `fk_worktree_project_id_project_id_fk` FOREIGN KEY (`project_id`) REFERENCES `project`(`id`) ON DELETE CASCADE
        );
      )LCMIG",
              R"LCMIG(
        INSERT INTO `worktree` (`project_id`, `directory`, `strategy`, `time_created`)
        SELECT
          `project_id`,
          `directory`,
          CASE
            WHEN `strategy` = 'git_worktree' THEN 'git'
            WHEN `strategy` IS NOT NULL THEN `strategy`
            WHEN `type` = 'git_worktree' THEN 'git'
          END,
          `time_created`
        FROM `project_directory`;
      )LCMIG",
          },
      },
      Migration{
          "20260819222447_session_viewed_state",
          true,
          {
              R"LCMIG(ALTER TABLE `session_v2` ADD `time_idle` integer;)LCMIG",
              R"LCMIG(ALTER TABLE `session_v2` ADD `time_viewed` integer;)LCMIG",
              R"LCMIG(ALTER TABLE `session_v2` ADD `idle_outcome` text;)LCMIG",
          },
      },
      Migration{
          "20260823191254_nullable_workspace_binding",
          false,
          {
              R"LCMIG(
        CREATE TABLE `__new_workspace` (
          `id` text PRIMARY KEY,
          `provider` text NOT NULL,
          `binding` text,
          `created_at` integer NOT NULL,
          `last_used_at` integer NOT NULL
        );
      )LCMIG",
              R"LCMIG(INSERT INTO `__new_workspace`(`id`, `provider`, `binding`, `created_at`, `last_used_at`) SELECT `id`, `provider`, `binding`, `created_at`, `last_used_at` FROM `workspace`;)LCMIG",
              R"LCMIG(DROP TABLE `workspace`;)LCMIG",
              R"LCMIG(ALTER TABLE `__new_workspace` RENAME TO `workspace`;)LCMIG",
          },
      },
      Migration{
          "20260910120000_clear_v1_session_permission",
          true,
          {
              R"LCMIG(UPDATE `session_v2` SET `permission` = NULL;)LCMIG",
          },
      },
      Migration{
          "20260923013825_project_time_active",
          true,
          {
              R"LCMIG(ALTER TABLE `project` ADD `time_active` integer DEFAULT 0 NOT NULL;)LCMIG",
              R"LCMIG(UPDATE `project` SET `time_active` = `time_updated`;)LCMIG",
          },
      },
      Migration{
          "20261007190000_azure_cli_external_credential",
          true,
          {
              R"LCMIG(
        UPDATE `credential`
        SET `value` = json_remove(json_set(`value`, '$.type', 'external'), '$.access', '$.refresh', '$.expires')
        WHERE `integration_id` = 'azure'
          AND json_extract(`value`, '$.type') = 'oauth'
          AND json_extract(`value`, '$.methodID') = 'azure-cli'
      )LCMIG",
          },
      },
      Migration{
          "20261010180456_project_time_archived",
          true,
          {
              R"LCMIG(ALTER TABLE `project` ADD `time_archived` integer;)LCMIG",
          },
      },
      Migration{
          "20261024002554_session_allowance",
          true,
          {
              R"LCMIG(ALTER TABLE `session_v2` ADD `allowance` real DEFAULT 0 NOT NULL;)LCMIG",
          },
      },
      Migration{
          "20261024175301_drop_session_allowance",
          true,
          {
              R"LCMIG(ALTER TABLE `session_v2` DROP COLUMN `allowance`;)LCMIG",
          },
      },
      Migration{
          "20261025123711_blob",
          true,
          {
              R"LCMIG(
        CREATE TABLE `blob_ref` (
          `session_id` text NOT NULL,
          `message_id` text NOT NULL,
          `hash` text NOT NULL,
          `seq` integer NOT NULL,
          CONSTRAINT `blob_ref_pk` PRIMARY KEY(`session_id`, `message_id`, `hash`),
          CONSTRAINT `fk_blob_ref_session_id_session_v2_id_fk` FOREIGN KEY (`session_id`) REFERENCES `session_v2`(`id`) ON DELETE CASCADE,
          CONSTRAINT `fk_blob_ref_hash_blob_hash_fk` FOREIGN KEY (`hash`) REFERENCES `blob`(`hash`) ON DELETE CASCADE
        );
      )LCMIG",
              R"LCMIG(
        CREATE TABLE `blob` (
          `hash` text PRIMARY KEY,
          `mime` text NOT NULL,
          `bytes` integer NOT NULL,
          `width` integer,
          `height` integer,
          `data` blob NOT NULL,
          `time_created` integer NOT NULL
        );
      )LCMIG",
              R"LCMIG(CREATE INDEX `blob_ref_hash_idx` ON `blob_ref` (`hash`);)LCMIG",
              R"LCMIG(CREATE INDEX `blob_ref_session_seq_idx` ON `blob_ref` (`session_id`,`seq`);)LCMIG",
          },
      },
      Migration{
          "20261025154125_drop_session_pending",
          true,
          {
              R"LCMIG(DROP INDEX IF EXISTS `session_pending_session_delivery_seq_idx`;)LCMIG",
              R"LCMIG(DROP INDEX IF EXISTS `session_pending_session_compaction_idx`;)LCMIG",
              R"LCMIG(DROP INDEX IF EXISTS `session_pending_session_admitted_seq_idx`;)LCMIG",
              R"LCMIG(DROP TABLE IF EXISTS `session_pending`;)LCMIG",
          },
      },
      Migration{
          "20261026223005_schedule",
          true,
          {
              R"LCMIG(
        CREATE TABLE `schedule` (
          `id` text PRIMARY KEY,
          `session_id` text,
          `name` text,
          `action` text NOT NULL,
          `when` text NOT NULL,
          `tz` text NOT NULL,
          `status` text DEFAULT 'active' NOT NULL,
          `next_due_at` integer,
          `ends_at` integer,
          `remaining_runs` integer,
          `run_count` integer DEFAULT 0 NOT NULL,
          `last_fired_at` integer,
          `last_message_id` text,
          `last_outcome` text,
          `retry_at` integer,
          `time_created` integer NOT NULL,
          `time_updated` integer NOT NULL,
          CONSTRAINT `fk_schedule_session_id_session_v2_id_fk` FOREIGN KEY (`session_id`) REFERENCES `session_v2`(`id`) ON DELETE CASCADE
        );
      )LCMIG",
              R"LCMIG(CREATE INDEX `schedule_session_idx` ON `schedule` (`session_id`);)LCMIG",
              R"LCMIG(CREATE INDEX `schedule_due_idx` ON `schedule` (`next_due_at`) WHERE "schedule"."status" = 'active' and "schedule"."next_due_at" is not null;)LCMIG",
          },
      },
      Migration{
          "20261029002625_session_part",
          true,
          {
              R"LCMIG(
        CREATE TABLE `session_part` (
          `message_id` text NOT NULL,
          `session_id` text NOT NULL,
          `ordinal` integer NOT NULL,
          `type` text NOT NULL,
          `call_id` text,
          `time_created` integer NOT NULL,
          `time_updated` integer NOT NULL,
          `data` text NOT NULL,
          CONSTRAINT `session_part_pk` PRIMARY KEY(`message_id`, `ordinal`),
          CONSTRAINT `fk_session_part_message_id_session_message_id_fk` FOREIGN KEY (`message_id`) REFERENCES `session_message`(`id`) ON DELETE CASCADE,
          CONSTRAINT `fk_session_part_session_id_session_v2_id_fk` FOREIGN KEY (`session_id`) REFERENCES `session_v2`(`id`) ON DELETE CASCADE
        );
      )LCMIG",
              R"LCMIG(CREATE INDEX `session_part_session_message_idx` ON `session_part` (`session_id`,`message_id`,`ordinal`);)LCMIG",
          },
      },
      Migration{
          "20261029073502_session_time_busy",
          true,
          {
              R"LCMIG(ALTER TABLE `session_v2` ADD `time_busy` integer;)LCMIG",
          },
      },
      Migration{
          "20261029165540_schedule_checks",
          true,
          {
              R"LCMIG(ALTER TABLE `schedule` ADD `check` text;)LCMIG",
              R"LCMIG(ALTER TABLE `schedule` ADD `checks` integer DEFAULT 0 NOT NULL;)LCMIG",
              R"LCMIG(ALTER TABLE `schedule` ADD `failures` integer DEFAULT 0 NOT NULL;)LCMIG",
              R"LCMIG(ALTER TABLE `schedule` ADD `state` text;)LCMIG",
          },
      },
      Migration{
          "20261030054400_job",
          true,
          {
              R"LCMIG(
        CREATE TABLE `job` (
          `notification_id` text PRIMARY KEY,
          `id` text NOT NULL,
          `session_id` text NOT NULL,
          `child_session_id` text,
          `kind` text NOT NULL,
          `title` text,
          `status` text NOT NULL,
          `output` text,
          `error` text,
          `recovery` text NOT NULL,
          `time_created` integer NOT NULL,
          `time_updated` integer NOT NULL
        );
      )LCMIG",
              R"LCMIG(CREATE INDEX `job_session_idx` ON `job` (`session_id`);)LCMIG",
              R"LCMIG(CREATE INDEX `job_child_session_idx` ON `job` (`child_session_id`);)LCMIG",
              R"LCMIG(CREATE INDEX `job_id_idx` ON `job` (`id`);)LCMIG",
              R"LCMIG(
        INSERT OR IGNORE INTO `job` (
          `notification_id`, `id`, `session_id`, `child_session_id`, `kind`, `title`,
          `status`, `output`, `error`, `recovery`, `time_created`, `time_updated`
        )
        SELECT
          json_extract(`value`, '$.notificationID'),
          json_extract(`value`, '$.id'),
          COALESCE(json_extract(`value`, '$.recovery.sessionID'), json_extract(`value`, '$.recovery.parentSessionID')),
          json_extract(`value`, '$.recovery.childSessionID'),
          json_extract(`value`, '$.recovery.kind'),
          COALESCE(
            json_extract(`value`, '$.recovery.command'),
            json_extract(`value`, '$.recovery.description'),
            json_extract(`value`, '$.recovery.path')
          ),
          json_extract(`value`, '$.status'),
          json_extract(`value`, '$.output'),
          json_extract(`value`, '$.error'),
          json_extract(`value`, '$.recovery'),
          `time_created`,
          `time_updated`
        FROM `kv`
        WHERE `key` LIKE 'job.background/%'
          AND json_extract(`value`, '$.notificationID') IS NOT NULL
          AND json_extract(`value`, '$.id') IS NOT NULL
          AND COALESCE(json_extract(`value`, '$.recovery.sessionID'), json_extract(`value`, '$.recovery.parentSessionID')) IS NOT NULL;
      )LCMIG",
              R"LCMIG(DELETE FROM `kv` WHERE `key` LIKE 'job.background/%';)LCMIG",
          },
      },
      Migration{
          "20261116043204_automation",
          true,
          {
              R"LCMIG(
        CREATE TABLE `automation` (
          `id` text PRIMARY KEY,
          `project_id` text NOT NULL,
          `session_id` text,
          `directory` text NOT NULL,
          `name` text NOT NULL,
          `trigger` text NOT NULL,
          `tz` text NOT NULL,
          `action` text NOT NULL,
          `status` text DEFAULT 'active' NOT NULL,
          `next_due_at` integer,
          `expires_at` integer,
          `run_count` integer DEFAULT 0 NOT NULL,
          `failures` integer DEFAULT 0 NOT NULL,
          `last_run_at` integer,
          `last_message_id` text,
          `last_outcome` text,
          `last_output` text,
          `retry_at` integer,
          `state` text,
          `time_created` integer NOT NULL,
          `time_updated` integer NOT NULL
        );
      )LCMIG",
              R"LCMIG(DROP INDEX IF EXISTS `schedule_session_idx`;)LCMIG",
              R"LCMIG(DROP INDEX IF EXISTS `schedule_due_idx`;)LCMIG",
              R"LCMIG(CREATE INDEX `automation_project_idx` ON `automation` (`project_id`);)LCMIG",
              R"LCMIG(CREATE INDEX `automation_session_idx` ON `automation` (`session_id`);)LCMIG",
              R"LCMIG(CREATE INDEX `automation_due_idx` ON `automation` (`next_due_at`) WHERE "automation"."status" = 'active' and "automation"."next_due_at" is not null;)LCMIG",
              R"LCMIG(
        INSERT INTO `automation` (
          `id`, `project_id`, `session_id`, `directory`, `name`, `trigger`, `tz`, `action`, `status`,
          `next_due_at`, `expires_at`, `run_count`, `last_run_at`, `last_message_id`, `last_outcome`,
          `retry_at`, `time_created`, `time_updated`
        )
        SELECT
          'aut_' || substr(s.`id`, 5),
          v.`project_id`,
          s.`session_id`,
          v.`directory`,
          coalesce(s.`name`, substr(json_extract(s.`action`, '$.prompt'), 1, 60)),
          CASE json_extract(s.`when`, '$.type')
            WHEN 'in' THEN json_object('type', 'at', 'at', strftime('%Y-%m-%dT%H:%M:%fZ', s.`next_due_at` / 1000.0, 'unixepoch'))
            ELSE s.`when`
          END,
          s.`tz`,
          json_object('type', 'prompt', 'prompt', json_extract(s.`action`, '$.prompt'), 'to', json_object('session', s.`session_id`)),
          s.`status`,
          s.`next_due_at`,
          s.`ends_at`,
          s.`run_count`,
          s.`last_fired_at`,
          s.`last_message_id`,
          s.`last_outcome`,
          s.`retry_at`,
          s.`time_created`,
          s.`time_updated`
        FROM `schedule` s
        JOIN `session_v2` v ON v.`id` = s.`session_id`
        WHERE s.`status` IN ('active', 'paused')
          AND s.`check` IS NULL
          AND s.`remaining_runs` IS NULL
          AND s.`next_due_at` IS NOT NULL;
      )LCMIG",
              R"LCMIG(DROP TABLE `schedule`;)LCMIG",
          },
      },
      Migration{
          "20261116181958_automation_event_position",
          true,
          {
              R"LCMIG(ALTER TABLE `automation` ADD `event_position` text;)LCMIG",
          },
      },
      Migration{
          "20261116213417_automation_active_index",
          true,
          {
              R"LCMIG(DROP INDEX IF EXISTS `automation_due_idx`;)LCMIG",
              R"LCMIG(CREATE INDEX `automation_active_idx` ON `automation` (`next_due_at`) WHERE "automation"."status" = 'active';)LCMIG",
          },
      },
      Migration{
          "20261119211416_machine",
          true,
          {
              R"LCMIG(
        CREATE TABLE `machine` (
          `id` text PRIMARY KEY,
          `time_created` integer NOT NULL
        );
      )LCMIG",
          },
      },
      Migration{
          "20261120004954_machine-key",
          true,
          {
              R"LCMIG(ALTER TABLE `machine` ADD `key` text;)LCMIG",
              R"LCMIG(CREATE UNIQUE INDEX `machine_key_idx` ON `machine` (`key`);)LCMIG",
          },
      },
      Migration{
          "20261123115523_space",
          true,
          {
              R"LCMIG(
        CREATE TABLE `space` (
          `space` text NOT NULL,
          `key` text NOT NULL,
          `value` text,
          `revision` integer NOT NULL,
          CONSTRAINT `space_pk` PRIMARY KEY(`space`, `key`)
        );
      )LCMIG",
              R"LCMIG(CREATE INDEX `space_revision_idx` ON `space` (`space`,`revision`);)LCMIG",
              R"LCMIG(CREATE INDEX `space_live_idx` ON `space` (`space`,`revision`) WHERE "space"."value" is not null;)LCMIG",
              R"LCMIG(CREATE INDEX `space_tombstone_idx` ON `space` (`space`,`revision`,`value`) WHERE "space"."value" is null;)LCMIG",
          },
      },
      Migration{
          "20261125001949_artifact",
          true,
          {
              R"LCMIG(
        CREATE TABLE `artifact` (
          `id` text PRIMARY KEY,
          `project_id` text NOT NULL,
          `session_id` text,
          `directory` text NOT NULL,
          `provider` text NOT NULL,
          `title` text NOT NULL,
          `entry` text NOT NULL,
          `url` text NOT NULL,
          `time_created` integer NOT NULL,
          `time_updated` integer NOT NULL
        );
      )LCMIG",
              R"LCMIG(CREATE INDEX `artifact_project_idx` ON `artifact` (`project_id`,`time_updated`);)LCMIG",
              R"LCMIG(CREATE INDEX `artifact_session_idx` ON `artifact` (`session_id`);)LCMIG",
              R"LCMIG(
        INSERT INTO `artifact` (
          `id`, `project_id`, `session_id`, `directory`, `provider`, `title`, `entry`, `url`, `time_created`, `time_updated`
        )
        SELECT
          json_extract(`value`, '$.info.id'),
          json_extract(`value`, '$.projectID'),
          json_extract(`value`, '$.info.sessionID'),
          json_extract(`value`, '$.directory'),
          json_extract(`value`, '$.info.provider'),
          json_extract(`value`, '$.info.title'),
          json_extract(`value`, '$.info.entry'),
          json_extract(`value`, '$.info.url'),
          json_extract(`value`, '$.info.time.created'),
          json_extract(`value`, '$.info.time.updated')
        FROM `kv`
        WHERE `key` >= 'artifact:item:' AND `key` < 'artifact:item;'
      )LCMIG",
              R"LCMIG(DELETE FROM `kv` WHERE `key` >= 'artifact:item:' AND `key` < 'artifact:item;')LCMIG",
          },
      },
      Migration{
          "20261125002931_artifact-provider",
          true,
          {
              R"LCMIG(ALTER TABLE `artifact` ADD `visibility` text;)LCMIG",
              R"LCMIG(ALTER TABLE `artifact` ADD `destination` text;)LCMIG",
              R"LCMIG(ALTER TABLE `artifact` ADD `manifest` text DEFAULT '{"spa":false,"bindings":[],"crons":[]}' NOT NULL;)LCMIG",
              R"LCMIG(ALTER TABLE `artifact` ADD `receipt` text;)LCMIG",
              R"LCMIG(UPDATE `artifact` SET `visibility` = 'private' WHERE `provider` = 'console';)LCMIG",
              R"LCMIG(UPDATE `artifact` SET `visibility` = 'local', `destination` = 'local' WHERE `provider` = 'local';)LCMIG",
          },
      },
      Migration{
          "20261201211559_inbox_wake_on_restart",
          true,
          {
              R"LCMIG(ALTER TABLE `session_inbox` ADD `wake_on_restart` integer DEFAULT false NOT NULL;)LCMIG",
          },
      },
      Migration{
          "20261203211648_session_parent_time_updated",
          true,
          {
              R"LCMIG(DROP INDEX IF EXISTS `session_v2_parent_idx`;)LCMIG",
              R"LCMIG(CREATE INDEX `session_v2_parent_time_updated_idx` ON `session_v2` (`parent_id`,`time_updated`);)LCMIG",
          },
      },
      Migration{
          "20261206024613_codemode_repl",
          true,
          {
              R"LCMIG(
        CREATE TABLE `codemode_repl_blob_ref` (
          `session_id` text NOT NULL,
          `hash` text NOT NULL,
          CONSTRAINT `codemode_repl_blob_ref_pk` PRIMARY KEY(`session_id`, `hash`),
          CONSTRAINT `fk_codemode_repl_blob_ref_session_id_session_v2_id_fk` FOREIGN KEY (`session_id`) REFERENCES `session_v2`(`id`) ON DELETE CASCADE
        );
      )LCMIG",
              R"LCMIG(
        CREATE TABLE `codemode_repl_blob` (
          `hash` text PRIMARY KEY,
          `bytes` integer NOT NULL,
          `data` blob NOT NULL
        );
      )LCMIG",
              R"LCMIG(
        CREATE TABLE `codemode_repl_session` (
          `session_id` text PRIMARY KEY,
          `mode_key` text NOT NULL,
          `visible_seq` integer NOT NULL,
          `root_blob` blob NOT NULL,
          `bytes` integer NOT NULL,
          `binding_names` text NOT NULL,
          `time_updated` integer NOT NULL,
          CONSTRAINT `fk_codemode_repl_session_session_id_session_v2_id_fk` FOREIGN KEY (`session_id`) REFERENCES `session_v2`(`id`) ON DELETE CASCADE
        );
      )LCMIG",
              R"LCMIG(CREATE INDEX `codemode_repl_blob_ref_hash_idx` ON `codemode_repl_blob_ref` (`hash`);)LCMIG",
          },
      },
      Migration{
          "20261206082423_codemode_repl_metadata",
          true,
          {
              R"LCMIG(ALTER TABLE `codemode_repl_session` ADD `metadata` text;)LCMIG",
              R"LCMIG(ALTER TABLE `codemode_repl_session` DROP COLUMN `mode_key`;)LCMIG",
              R"LCMIG(ALTER TABLE `codemode_repl_session` DROP COLUMN `binding_names`;)LCMIG",
          },
      },
      Migration{
          "20261209143635_add_env_secret",
          true,
          {
              R"LCMIG(
        CREATE TABLE `env_secret` (
          `id` text PRIMARY KEY,
          `name` text NOT NULL,
          `scope` text NOT NULL,
          `scope_key` text NOT NULL,
          `project_id` text,
          `value` text NOT NULL,
          `time_created` integer NOT NULL,
          `time_updated` integer NOT NULL,
          CONSTRAINT `fk_env_secret_project_id_project_id_fk` FOREIGN KEY (`project_id`) REFERENCES `project`(`id`) ON DELETE CASCADE
        );
      )LCMIG",
              R"LCMIG(CREATE UNIQUE INDEX `env_secret_scope_key_name_idx` ON `env_secret` (`scope_key`,`name`);)LCMIG",
          },
      },
      Migration{
          "20261209191917_session_media_blobs",
          true,
          {
              R"LCMIG(
        CREATE TABLE `blob_ref_v2` (
          `session_id` text NOT NULL,
          `message_id` text NOT NULL,
          `blob_id` text NOT NULL,
          `seq` integer NOT NULL,
          CONSTRAINT `blob_ref_v2_pk` PRIMARY KEY(`session_id`, `message_id`, `blob_id`),
          CONSTRAINT `fk_blob_ref_v2_session_id_session_v2_id_fk` FOREIGN KEY (`session_id`) REFERENCES `session_v2`(`id`) ON DELETE CASCADE,
          CONSTRAINT `fk_blob_ref_v2_blob_id_blob_v2_id_fk` FOREIGN KEY (`blob_id`) REFERENCES `blob_v2`(`id`) ON DELETE CASCADE
        );
      )LCMIG",
              R"LCMIG(CREATE INDEX `blob_v2_session_hash_idx` ON `blob_v2` (`session_id`,`hash`);)LCMIG",
              R"LCMIG(CREATE INDEX `blob_ref_v2_blob_idx` ON `blob_ref_v2` (`blob_id`);)LCMIG",
              R"LCMIG(CREATE INDEX `blob_ref_v2_session_seq_idx` ON `blob_ref_v2` (`session_id`,`seq`);)LCMIG",
          },
      },
      Migration{
          "20261210063519_automation_timeout",
          true,
          {
              R"LCMIG(ALTER TABLE `automation` ADD `timeout` text;)LCMIG",
          },
      },
      Migration{
          "20261218030000_session_doorbell",
          true,
          {
              R"LCMIG(ALTER TABLE `session_v2` ADD `doorbell` integer DEFAULT false NOT NULL;)LCMIG",
              R"LCMIG(CREATE INDEX `session_v2_doorbell_idx` ON `session_v2` (`id`) WHERE "session_v2"."doorbell" = 1;)LCMIG",
              R"LCMIG(UPDATE `session_v2` SET `doorbell` = 1 WHERE `id` IN (SELECT `session_id` FROM `session_inbox` WHERE `wake_on_restart` = 1);)LCMIG",
              R"LCMIG(UPDATE `session_inbox` SET `wake_on_restart` = 0 WHERE `wake_on_restart` = 1;)LCMIG",
          },
      },
      Migration{
          "20261220221803_clear_env_secret",
          true,
          {
              R"LCMIG(DELETE FROM `env_secret`;)LCMIG",
          },
      },
  };
  return migrations;
}

}  // namespace

const std::vector<Migration> &all() { return registry(); }

const Migration *find(std::string_view id) {
  const auto &migrations = registry();
  const auto found = std::find_if(migrations.begin(), migrations.end(),
                                   [&](const Migration &migration) { return migration.id == id; });
  return found == migrations.end() ? nullptr : &*found;
}

std::vector<std::string> ids() {
  std::vector<std::string> out;
  out.reserve(registry().size());
  for (const auto &migration : registry()) out.push_back(migration.id);
  return out;
}

}  // namespace lazycode::schema::database_migrations
