#pragma once
#include "../../../Shared/rarity.h"

class CEntity;
bool CanPerceiveGhost(const CEntity* observer, ERarity rarity = ERarity::Common);
bool CanSeeGhost(const CEntity* observer);
