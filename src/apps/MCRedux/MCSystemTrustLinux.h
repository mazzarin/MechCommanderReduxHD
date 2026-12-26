#pragma once

#include "MCSystemTrust.h"

/// <summary>
/// Port-only: trust by Mbed TLS's own check of a chain against the authorities in the system's file of them
/// (MCCertificates.h), which is Linux's <see cref="MCMakeSystemTrust"/>; the Mac's tests run it too.
/// </summary>
std::unique_ptr<MCTlsLink::MCTrust> MCMakeCertificateFileTrust();
