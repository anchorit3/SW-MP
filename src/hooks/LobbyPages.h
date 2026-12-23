#pragma once

#include "GuiKit.h"

#include "../net/MpSession.h"

#include <cstdint>

namespace swmp::lobby {

enum class Page { Lobby, Team, Base, News, Count };

void OpenPage(Page page);
void ResetToLobbyPage();

void BindLobby(void* window);
void UpdateLobby();
void OnLobbyMouse(void* widget, const uint32_t* message);

void BindTeamPage(void* window);
void UpdateTeamPage(const PlayerFleetConfig& config);
void BindBasePage(void* window);
void MoveCursorOnBasePage(gui::Point cursor);
void UpdateBasePage(const SessionSnapshot& session);

}
