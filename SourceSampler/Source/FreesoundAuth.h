/*
  ==============================================================================

    FreesoundAuth.h

    Logging in to Freesound with OAuth2 (needed to download the original
    quality files of the sounds instead of their previews). The flow is the
    one Freesound offers to apps that can't receive a redirect: the user opens
    the authorization page in the browser, allows SOURCE, copies the code that
    Freesound shows and pastes it in SOURCE, which exchanges it for an access
    token (valid for 24 hours) and a refresh token (used to get new access
    tokens without logging in again).

    The OAuth client is the Freesound API application of SOURCE: its client ID
    (FREESOUND_CLIENT_ID) and its API key, which is the client secret. The
    application's redirect URI must be Freesound's own "permission granted"
    page (https://freesound.org/home/app_permissions/permission_granted/), which
    shows the code to the user.

    The requests are blocking: call them from a background thread.

  ==============================================================================
*/

#pragma once

#include <JuceHeader.h>

namespace FreesoundAuth
{
    inline const juce::String baseURL = "https://freesound.org/apiv2";

    /** Page where the user allows SOURCE to access their account (opened in the browser). */
    inline juce::String getAuthorizeURL (const juce::String& clientID)
    {
        return baseURL + "/oauth2/authorize/?client_id=" + juce::URL::addEscapeChars (clientID, true) + "&response_type=code";
    }

    /** The authorization code from what the user pasted: the code itself, or the URL of the page that shows it. */
    inline juce::String extractCode (const juce::String& pasted)
    {
        auto text = pasted.trim();
        if (text.contains ("code="))
            text = text.fromFirstOccurrenceOf ("code=", false, false).upToFirstOccurrenceOf ("&", false, false);
        return text.removeCharacters (" \t\r\n\"'");
    }

    struct Tokens
    {
        juce::String accessToken, refreshToken;
        juce::int64 expiresAtMs = 0;  // Time (juce::Time::currentTimeMillis) when the access token expires

        bool isValid() const { return accessToken.isNotEmpty(); }
        /** The access token expires within the margin (it is refreshed in advance so downloads don't fail). */
        bool needsRefresh (juce::int64 nowMs, juce::int64 marginMs = 60 * 60 * 1000) const
        {
            return refreshToken.isNotEmpty() && nowMs >= expiresAtMs - marginMs;
        }
    };

    /** Tokens from the JSON answer of the token endpoint (empty if it has no access token). */
    inline Tokens parseTokenResponse (const juce::var& json, juce::int64 nowMs)
    {
        Tokens tokens;
        tokens.accessToken = json.getProperty ("access_token", {}).toString();
        tokens.refreshToken = json.getProperty ("refresh_token", {}).toString();
        const juce::int64 expiresIn = (juce::int64) json.getProperty ("expires_in", 86400);  // Seconds (24 hours by default)
        tokens.expiresAtMs = nowMs + expiresIn * 1000;
        if (tokens.accessToken.isEmpty())
            return {};
        return tokens;
    }

    struct Response
    {
        int status = 0;   // HTTP status (0 if the request failed)
        juce::var json;
        /** A message for the user when the request failed. */
        juce::String getError() const
        {
            if (status == 0)
                return "Could not connect to Freesound";
            const auto description = json.getProperty ("error_description", json.getProperty ("detail", json.getProperty ("error", {}))).toString();
            return "Freesound error " + juce::String (status) + (description.isNotEmpty() ? ": " + description : juce::String());
        }
    };

    inline Response request (juce::URL url, const juce::String& headers)
    {
        Response response;
        int status = 0;
        auto options = juce::URL::InputStreamOptions (juce::URL::ParameterHandling::inAddress)
                           .withConnectionTimeoutMs (15000).withStatusCode (&status).withExtraHeaders (headers);
        if (auto stream = url.createInputStream (options))
        {
            response.json = juce::JSON::parse (stream->readEntireStreamAsString());
            response.status = status;
        }
        return response;
    }

    /** Exchanges an authorization code (grantType "authorization_code") or a refresh token ("refresh_token") for new tokens. */
    inline Response requestTokens (const juce::String& clientID, const juce::String& clientSecret, const juce::String& grantType, const juce::String& codeOrRefreshToken)
    {
        juce::StringPairArray parameters;
        parameters.set ("client_id", clientID);
        parameters.set ("client_secret", clientSecret);
        parameters.set ("grant_type", grantType);
        parameters.set (grantType == "refresh_token" ? "refresh_token" : "code", codeOrRefreshToken);
        juce::StringArray body;
        for (const auto& key : parameters.getAllKeys())
            body.add (key + "=" + juce::URL::addEscapeChars (parameters[key], true));
        const auto url = juce::URL (baseURL + "/oauth2/access_token/").withPOSTData (body.joinIntoString ("&"));
        return request (url, "Content-Type: application/x-www-form-urlencoded");
    }

    /** The user's profile ("username", ...). */
    inline Response requestMe (const juce::String& accessToken)
    {
        return request (juce::URL (baseURL + "/me/"), "Authorization: Bearer " + accessToken);
    }
}
