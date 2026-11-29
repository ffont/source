/*
  ==============================================================================

    api_key.h
    Created: 10 Sep 2019 5:48:01pm
    Author:  Frederic Font Corbera

  ==============================================================================
*/

#pragma once

#define FREESOUND_API_KEY "YOUR_API_KEY_HERE"

// Client ID of the same Freesound API application (from https://freesound.org/apiv2/apply/), needed to log in to
// Freesound (to download full quality sounds). The application's redirect URI must be
// https://freesound.org/home/app_permissions/permission_granted/ (Freesound then shows the code to paste in SOURCE).
// Leave it empty to build without login.
#define FREESOUND_CLIENT_ID ""
