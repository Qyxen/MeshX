// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <cstdint>
#include <string>
#include <utility>
#include <variant>

namespace cad2dagmc {

enum class ErrorCode {
  Ok = 0,
  InvalidArgument,
  IoError,
  UnsupportedFormat,
  GeometryError,
  ImprintError,
  FacetingError,
  VerificationError,
  Cancelled,
  InternalError,
};

struct Error {
  ErrorCode code = ErrorCode::InternalError;
  std::string message;
  std::uint32_t entity_id = 0;
};

template <typename T>
class Result {
 public:
  Result(T value) : data_(std::move(value)) {}
  Result(Error err) : data_(std::move(err)) {}

  static Result ok(T value) { return Result(std::move(value)); }
  static Result err(ErrorCode code, std::string msg, std::uint32_t id = 0) {
    return Result(Error{code, std::move(msg), id});
  }

  bool is_ok() const { return std::holds_alternative<T>(data_); }
  bool is_err() const { return !is_ok(); }
  explicit operator bool() const { return is_ok(); }

  T& value() & { return std::get<T>(data_); }
  const T& value() const& { return std::get<T>(data_); }
  T&& value() && { return std::get<T>(std::move(data_)); }

  const Error& error() const { return std::get<Error>(data_); }

 private:
  std::variant<T, Error> data_;
};

template <>
class Result<void> {
 public:
  Result() = default;
  Result(Error err) : error_(std::move(err)) {}

  static Result ok() { return Result(); }
  static Result err(ErrorCode code, std::string msg, std::uint32_t id = 0) {
    return Result(Error{code, std::move(msg), id});
  }

  bool is_ok() const { return error_.code == ErrorCode::Ok; }
  bool is_err() const { return !is_ok(); }
  explicit operator bool() const { return is_ok(); }

  const Error& error() const { return error_; }

 private:
  Error error_{ErrorCode::Ok, "", 0};
};

using Status = Result<void>;

}  // namespace cad2dagmc
