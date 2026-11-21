// SPDX-License-Identifier: BSD-3-Clause
#pragma once

#include <QString>
#include <QStringList>

namespace cad2dagmc::gui {

// Splits a command line into tokens, preserving single- and double-quoted strings.
QStringList split_command_tokens(const QString& line);

// Formats a concise help reference for the cad2dagmc> command console.
QString command_help_text();

// Single source of truth for Tab-completion command names.
QStringList known_command_names();

// Returns true if the command mutates api::Project (must not run while busy).
bool is_mutating_command(const QString& cmd_name);

// Quotes a path or string argument if it contains whitespace.
QString quote_command_arg(const QString& arg);

}  // namespace cad2dagmc::gui
