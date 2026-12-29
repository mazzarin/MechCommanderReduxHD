#pragma once

#include "MCHttpGet.h"

/// <summary>
/// Port-only: the transfer over curl (MCCurl.h), which is Linux's <see cref="MCMakeHttpGet"/>; the Mac's tests run it
/// too. Waits <paramref name="step"/> for each step, as <see cref="MCMakeHttpGetWaiting"/>.
/// </summary>
std::unique_ptr<MCHttpSource::MCGet> MCMakeCurlGet(std::chrono::milliseconds step = HttpStepTime);
