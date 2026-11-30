// SPDX-FileCopyrightText: 2026 Raphael Eismann
// SPDX-License-Identifier: GPL-3.0-or-later
#include "HttpTransport.h"

std::optional<std::string> HttpResponse::header(const std::string& lowerCaseName) const
{
    for (const auto& [name, value] : headers)
        if (name == lowerCaseName)
            return value;
    return std::nullopt;
}

bool isTransient(TransportError error)
{
    return error == TransportError::connectFailed || error == TransportError::timedOut
           || error == TransportError::connectionLost;
}

HttpOutcome outcomeOf(const HttpResponse& response)
{
    if (response.error == TransportError::aborted)
        return HttpOutcome::aborted;
    if (response.error != TransportError::none)
        return isTransient(response.error) ? HttpOutcome::transient : HttpOutcome::permanent;
    const int status = response.status;
    if (status >= 200 && status < 300)
        return HttpOutcome::ok;
    if (status == 408 || status == 425 || status == 429 || status >= 500)
        return HttpOutcome::transient;
    return HttpOutcome::permanent;
}
