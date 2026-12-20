#include "../game_config.h"

// Some defaults read earlier variables. Keep dynamic initializers in one ordered translation unit.
namespace game_config
{
#include "server_defaults.inc"
#include "petal_defaults.inc"
#include "mob_defaults.inc"
#include "world_defaults.inc"
}
