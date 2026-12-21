#include "FirmwareIntake.h"

#if CROSSMX_WIRELESS_UPDATE

#include <cstring>

#include "Crypto.h"

namespace wirelessupdate {

namespace {

std::optional<Error> refusal(const ImageClaim& claim, const IntakeTarget& target) {
  if (claim.size == 0) return Error::BadRequest;
  if (claim.board != std::string_view(board_tag::boardName(), board_tag::boardNameLen())) return Error::WrongBoard;
  if (claim.size > maxImageSize(target.slotSize)) return Error::TooLarge;
  if (!target.sdPresent) return Error::NoSd;
  if (target.sdFree < claim.size + FREE_SPACE_MARGIN) return Error::NotEnoughSpace;
  return std::nullopt;
}

}  // namespace

std::optional<Error> FirmwareIntake::begin(const ImageClaim& claim, const IntakeTarget& target) {
  if (receiving) return Error::Busy;
  auto error = refusal(claim, target);
  if (!error && !sha256.start()) error = Error::UploadAborted;
  if (error) {
    lastError = *error;
    return error;
  }

  declaredSize = static_cast<uint32_t>(claim.size);
  received = 0;
  hashDeclared = claim.sha256 != nullptr;
  if (hashDeclared) memcpy(declaredSha256, claim.sha256, HASH_SIZE);
  tagScanner = {};
  receiving = true;
  if (!sink.open()) return fail(Error::UploadAborted);
  return std::nullopt;
}

std::optional<Error> FirmwareIntake::write(const uint8_t* data, const size_t len) {
  if (!receiving) return lastError;
  if (len == 0) return std::nullopt;
  if (len > declaredSize - received) return fail(Error::UploadAborted);
  // Untagged images pass, as in every other update path.
  tagScanner.feed(data, len);
  if (tagScanner.mismatch()) return fail(Error::WrongBoard);
  if (!sha256.update(data, len) || !sink.write(data, len)) return fail(Error::UploadAborted);
  received += static_cast<uint32_t>(len);
  return std::nullopt;
}

std::optional<Error> FirmwareIntake::finish(uint8_t (&computed)[HASH_SIZE]) {
  if (!receiving) return lastError;
  if (received != declaredSize || !sha256.finish(computed)) return fail(Error::UploadAborted);
  if (hashDeclared && !constantTimeEqual(computed, declaredSha256, HASH_SIZE)) return fail(Error::BadHash);
  if (!sink.commit()) return fail(Error::UploadAborted);
  receiving = false;
  lastError = Error::UploadAborted;  // for calls after the upload ended
  return std::nullopt;
}

void FirmwareIntake::abort() {
  if (receiving) fail(Error::UploadAborted);
}

Error FirmwareIntake::fail(const Error error) {
  sink.discard();
  receiving = false;
  lastError = error;
  return error;
}

}  // namespace wirelessupdate

#endif  // CROSSMX_WIRELESS_UPDATE
