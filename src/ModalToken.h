// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <juce_core/juce_core.h>

#include <optional>

// The Modal credentials. They reach the separator only through the child's environment;
// no message, log or string representation ever carries either value.
struct ModalToken
{
    juce::String id, secret;

    // A printable description that names neither value.
    juce::String toString() const;
};

// Read order: MODAL_TOKEN_ID/MODAL_TOKEN_SECRET in `environment`, then
// <home>/.config/a3-tunes/modal.token (refused unless only the owner can read it),
// then <home>/.modal.toml: the profile named by MODAL_PROFILE, else the table marked
// active = true, else [default]. An empty home (HOME unset or relative) reads no files. On failure returns nullopt and sets
// `problem`, which names files but never their content.
std::optional<ModalToken> readToken(const juce::StringPairArray& environment,
                                    const juce::File& home,
                                    juce::String& problem);

// Where readToken finds the token, for the Settings window: the source, never a value.
enum class TokenSource
{
    environment, // MODAL_TOKEN_ID and MODAL_TOKEN_SECRET
    tokenFile,   // <home>/.config/a3-tunes/modal.token
    modalToml,   // <home>/.modal.toml
    missing      // none usable; `problem` says why, as readToken does
};
TokenSource tokenSource(const juce::StringPairArray& environment, const juce::File& home, juce::String& problem);
// "found via env (...)", "found via token file (...)", "found via ~/.modal.toml", "missing: <problem>".
juce::String describeTokenSource(TokenSource, const juce::String& problem);

// Writes <home>/.config/a3-tunes/modal.token with mode 0600 in a directory with mode 0700.
bool saveToken(const juce::File& home, const ModalToken& token, juce::String& problem);

// MODAL_TOKEN_ID and MODAL_TOKEN_SECRET for the separator's environment.
juce::StringPairArray environmentFor(const ModalToken& token);

juce::File tokenFile(const juce::File& home);

// Trims surrounding whitespace (newline, CRLF) and one pair of matching quotes.
juce::String cleanTokenValue(const juce::String& raw);
