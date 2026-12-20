#pragma once

#include "units.h"

namespace game_config
{
extern std::string account_data_path;
// 账号运行时使用 MySQL；account_data_path 仅保留给一次性 JSON 迁移。
extern std::string account_backend;
extern bool account_registration_requires_invite;
extern std::string mysql_host;
extern int mysql_port;
extern std::string mysql_user;
// 真实密码优先通过 FLORRBT_MYSQL_PASSWORD 环境变量提供，沿用邮件密码的覆盖机制。
extern std::string mysql_password;
extern std::string mysql_database;
extern std::string unique_petal_data_path;
extern std::string server_log_path;
extern std::string startup_commands_path;
extern std::string hot_reload_directory;
extern std::string hot_reload_request_path;
extern std::string hot_reload_default_candidate;
extern int detachment_field_cell_size;
extern bool startup_config_locked;
inline void LockStartupConfig() { startup_config_locked = true; }
enum class EEmailPolicy : std::uint8_t
{
    Disabled = 0,
    Optional = 1,
    Required = 2,
};

extern int email_enabled;
inline EEmailPolicy GetEmailPolicy()
{
    return static_cast<EEmailPolicy>(std::clamp(email_enabled, static_cast<int>(EEmailPolicy::Disabled),
                                                static_cast<int>(EEmailPolicy::Required)));
}
inline bool IsEmailBindingEnabled() { return GetEmailPolicy() != EEmailPolicy::Disabled; }
inline bool IsEmailBindingRequired() { return GetEmailPolicy() == EEmailPolicy::Required; }
extern std::string email_username;
extern std::string email_password;
extern std::string email_from_address;
extern std::string email_from_name;
extern std::string email_smtp_host;
extern int email_smtp_ssl_port;
extern int email_smtp_starttls_port;
extern std::string email_smtp_security;
extern std::string email_imap_host;
extern int email_imap_ssl_port;
extern int email_connect_timeout_seconds;
extern int email_send_timeout_seconds;
extern int email_verification_code_digits;
extern int email_verification_ttl_seconds;
extern int email_verification_resend_cooldown_seconds;
extern int email_verification_ip_cooldown_seconds;
extern int email_verification_queue_limit;
extern int email_verification_max_attempts;
extern int min_craft_report_rarity;
extern int min_drop_report_rarity;
extern int min_mob_spawn_report_rarity;
extern float default_acceleration;
// 在原型加速度之后统一缩放；静止实体仍保持零加速度。
extern float mob_acceleration_multiplier;
extern float flower_acceleration_multiplier;
}
