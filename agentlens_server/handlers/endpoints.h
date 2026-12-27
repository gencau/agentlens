#pragma once

// Every request handler, for main.cpp. Each topic has its own module:
//   repo_handlers           /api/health, /api/repos, /api/analyze
//   commits_handler         /api/getcommits
//   code_evolution_handler  /api/codeevolution
//   references_handler      /api/references
//   topics_handler          /api/topics
//   permissions_handler     /api/permissions, /api/permission-history
// What they share (replies, snapshot loading, saved results) is in handler_common.

#include "repo_handlers.h"
#include "commits_handler.h"
#include "code_evolution_handler.h"
#include "references_handler.h"
#include "topics_handler.h"
#include "permissions_handler.h"
