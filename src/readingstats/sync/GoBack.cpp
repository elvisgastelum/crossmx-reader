#if CROSSMX_READING_STATS

#include "GoBack.h"

#include <HalStorage.h>
#include <I18n.h>

#include <cmath>
#include <cstdio>
#include <utility>

#include "sync/SyncEngine.h"

void GoBack::open(const std::string& bookPath) {
  offered = false;
  unsavedPages = 0;
  // Most books open without the file, and the document id can cost reads across the whole book.
  if (!Storage.exists(pendingPosition::PATH) && !Storage.exists(pendingPosition::BACKUP_PATH)) return;
  const std::string book = syncEngine::documentId(bookPath);
  if (book.empty()) return;
  pendingPosition::Move move;
  if (!pendingPosition::loadMove(book, move)) {
    pendingPosition::endOtherMove(book);
    return;
  }
  snprintf(text, sizeof(text), tr(STR_RS_GO_BACK_TO), static_cast<int>(std::lround(move.oldPercentage * 100.0f)));
  offered = true;
}

void GoBack::savePagesRead(const std::string& bookPath) {
  if (unsavedPages == 0) return;
  const uint8_t pages = std::exchange(unsavedPages, 0);
  const std::string book = syncEngine::documentId(bookPath);
  if (book.empty()) return;  // the book could not be read: these pages do not count
  for (uint8_t i = 0; i < pages && offered; ++i) offered = pendingPosition::pageRead(book);
}

std::optional<pendingPosition::Move> GoBack::use(const std::string& bookPath) {
  if (!offered) return std::nullopt;
  const std::string book = syncEngine::documentId(bookPath);
  pendingPosition::Move move;
  if (!pendingPosition::loadMove(book, move)) return std::nullopt;
  offered = false;
  unsavedPages = 0;
  pendingPosition::moveUsed(book);
  return move;
}

void GoBack::closed(const std::string& bookPath) {
  if (!offered) return;
  offered = false;
  unsavedPages = 0;
  // Home and another book end the move alike.
  pendingPosition::bookLeft(syncEngine::documentId(bookPath), pendingPosition::Leave::HOME);
}

#endif
