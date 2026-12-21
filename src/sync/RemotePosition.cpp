#include <GfxRenderer.h>
#include <Logging.h>
#include <ProgressMapper.h>

#include <utility>

#include "SyncEngine.h"

namespace {
CrossPointPosition mapRecord(const std::shared_ptr<Epub>& epub, GfxRenderer& renderer, const CrossPointPosition& local,
                             const KOReaderProgress& progress) {
  // The standard KOReader progress XPath is the authoritative content anchor.
  // The CrossPoint server's existing rich page hints remain a legacy fallback.
  const SavedProgressPosition koPos = {progress.progress, progress.percentage};
  CrossPointPosition mapped = ProgressMapper::toCrossPoint(epub, koPos, renderer, local.spineIndex, local.totalPages);
  if (!mapped.hasVisibleTextOffset && progress.position.has_value()) {
    // toCrossPoint above already tried koPos.xpath; if the rich position carries the same XPath,
    // tell fromRichPosition to skip re-resolving it and use its page hints directly.
    const bool sameXPath = progress.position->xpath == progress.progress;
    if (const auto richMapped = ProgressMapper::fromRichPosition(epub, *progress.position, renderer, sameXPath)) {
      mapped = *richMapped;
    }
  }
  return mapped;
}
}  // namespace

namespace syncEngine {

RemoteComparison compareRemote(const std::shared_ptr<Epub>& epub, GfxRenderer& renderer,
                               const CrossPointPosition& local, const float localPercentage, KOReaderProgress& remote,
                               std::optional<KOReaderProgress>& alternate) {
  CrossPointPosition position = mapRecord(epub, renderer, local, remote);
  if (alternate.has_value()) {
    const CrossPointPosition alternatePosition = mapRecord(epub, renderer, local, *alternate);
    if (selectRemoteRecord(position, remote.percentage, alternatePosition, alternate->percentage) ==
        RemoteRecordChoice::Alternate) {
      remote = std::move(*alternate);
      position = alternatePosition;
      LOG_DBG("KOSync", "Selected alternate remote record after mapped-position comparison");
    } else {
      LOG_DBG("KOSync", "Kept primary remote record after mapped-position comparison");
    }
  }
  const ProgressComparison decision = compareProgress(local, localPercentage, position, remote.percentage);
  return {decision, position};
}

}  // namespace syncEngine
