#pragma once

#include <cstddef>
#include <cstdint>

// Wire contract of the wireless firmware update; docs/wireless-update.md is the reference.
namespace wirelessupdate {

// Raise when a client that follows the previous contract would stop working.
inline constexpr int PROTOCOL_VERSION = 1;

inline constexpr const char* ROUTE_REQUEST = "/api/update/request";
inline constexpr const char* ROUTE_NONCE = "/api/update/nonce";
inline constexpr const char* ROUTE_UPLOAD = "/api/update/upload";

// Raw byte counts; every binary value travels as lowercase hex.
inline constexpr size_t HASH_SIZE = 32;
inline constexpr size_t NONCE_SIZE = 16;
inline constexpr size_t TOKEN_SIZE = 16;
inline constexpr size_t REQUEST_ID_SIZE = 16;

// Text lengths without the terminator. The board limit is the longest name board_tag::Scanner reads.
inline constexpr size_t MIN_COMPUTER_ID_LENGTH = 16;
inline constexpr size_t MAX_COMPUTER_ID_LENGTH = 32;
inline constexpr size_t MAX_BOARD_LENGTH = 23;

enum class Error : uint8_t {
  Busy,
  Denied,
  TimedOut,
  RateLimited,
  NotReady,
  NoSd,
  NotEnoughSpace,
  TooLarge,
  WrongBoard,
  BadProof,
  BadToken,
  BadHash,
  UploadAborted,
  BadRequest,
};

// The "error" value of the JSON answer.
constexpr const char* errorCode(const Error error) {
  switch (error) {
    case Error::Busy:
      return "busy";
    case Error::Denied:
      return "denied";
    case Error::TimedOut:
      return "timed_out";
    case Error::RateLimited:
      return "rate_limited";
    case Error::NotReady:
      return "not_ready";
    case Error::NoSd:
      return "no_sd";
    case Error::NotEnoughSpace:
      return "not_enough_space";
    case Error::TooLarge:
      return "too_large";
    case Error::WrongBoard:
      return "wrong_board";
    case Error::BadProof:
      return "bad_proof";
    case Error::BadToken:
      return "bad_token";
    case Error::BadHash:
      return "bad_hash";
    case Error::UploadAborted:
      return "upload_aborted";
    case Error::BadRequest:
      break;
  }
  return "bad_request";
}

constexpr int httpStatus(const Error error) {
  switch (error) {
    case Error::Denied:
    case Error::BadProof:
    case Error::BadToken:
      return 403;
    case Error::Busy:
      return 409;
    case Error::TimedOut:
      return 410;
    case Error::TooLarge:
      return 413;
    case Error::WrongBoard:
    case Error::BadHash:
      return 422;
    case Error::RateLimited:
      return 429;
    case Error::NotReady:
    case Error::NoSd:
      return 503;
    case Error::NotEnoughSpace:
      return 507;
    case Error::UploadAborted:
    case Error::BadRequest:
      break;
  }
  return 400;
}

}  // namespace wirelessupdate
