// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
// Which separation server Tunes talks to, and how a client for it is made (Plan 13.6 D, "Settings
// and token"): the server's address in ~/.config/a3-tunes/separation.endpoint, the token from
// SeparationToken, both read before anything is uploaded.
#pragma once

#include "SeparationService.h"

#include <juce_core/juce_core.h>

#include <functional>
#include <memory>
#include <optional>

// The address as Tunes keeps it: scheme://host[:port][/path], without user:password, query,
// fragment or a trailing slash. A bare "host" becomes https://host. Plain http:// only to a host
// plainHttpAllowedTo accepts; anywhere else the token would cross networks unencrypted. On failure
// returns nullopt and sets `problem`. The one rule for `server set`, `--endpoint`, the stored file
// and the Settings window.
std::optional<juce::String> normaliseSeparationEndpoint(const juce::String& raw, juce::String& problem);

// The hosts plain http may go to: the name "localhost" (any case), and literal addresses in
// 127.0.0.0/8, 10.0.0.0/8, 172.16.0.0/12, 192.168.0.0/16, 169.254.0.0/16 (link-local), ::1,
// fe80::/10 (link-local, a zone "%25eth0" allowed) and fc00::/7 (unique-local, IPv6's RFC 1918).
// IPv4 only as four plain decimal parts (no "127.1", no leading zeros, which some resolvers read as
// octal). No other name: what a name resolves to is known only once the token is on its way, and a
// ".local" name is answered by whoever on the network answers first. `host` is the URL's host as
// written, IPv6 in brackets, without the port.
bool plainHttpAllowedTo(const juce::String& host);

// True for a normalised address that is plain http (the token travels unencrypted on that network).
bool isPlainHttpEndpoint(const juce::String& normalisedEndpoint);
extern const char* const plainHttpWarning;

juce::File separationEndpointFile(const juce::File& home);

// The stored address, checked again (the file may have been edited by hand). nullopt with
// `problem` when none is set or it is unusable.
std::optional<juce::String> readSeparationEndpoint(const juce::File& home, juce::String& problem);

// Normalises `raw` and stores it; the stored form is returned through `stored`.
bool saveSeparationEndpoint(const juce::File& home, const juce::String& raw, juce::String& stored,
                            juce::String& problem);

// The server and its token for one run: `override` (prepare's --endpoint) wins over the stored
// address; the token comes from the environment or the token file. Nothing goes over the network.
std::optional<ServiceEndpoint> resolveSeparationEndpoint(const juce::String& override,
                                                         const juce::StringPairArray& environment,
                                                         const juce::File& home, juce::String& problem);

using SeparationClientFactory = std::function<std::unique_ptr<SeparationClient>(const ServiceEndpoint&)>;

// A client over libcurl with the contract's timeouts and real waits.
std::unique_ptr<SeparationClient> makeHttpSeparationClient(const ServiceEndpoint& endpoint);

// "api 1.0, image 03.4 (v03.4-0-g0000000), cuda NVIDIA A10 (24 GB)" and one line per model set,
// the default and weights state named. Never the token.
juce::String describeServiceInfo(const ServiceInfo& info);

// "licence of set space4: scnet_xl_ihf: ...; mdx23c_drumsep_6stem: ..." (plan F: printed before
// the cost line).
juce::String describeModelSetLicences(const ModelSetInfo& set);
