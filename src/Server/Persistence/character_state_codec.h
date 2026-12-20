#pragma once
#include "character_state.h"
#include <string>
#include <vector>
class CJsonValue;
struct SPlayerAccount;
bool ValidateCharacterLocation(const SCharacterLocation&, std::string* error = nullptr);
bool ReadCharacterState(const CJsonValue*, SCharacterState&, std::string* error);
std::string CharacterStateJson(const SCharacterState&);
bool ReadCharacterRewards(const CJsonValue*, SCharacterRewardState&, std::string* error);
std::string CharacterRewardsJson(const SCharacterRewardState&);
bool ValidateAccountCharacters(std::vector<SPlayerAccount>&, bool& migrated, std::string* error);
