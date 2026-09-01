/*
 * Copyright © 2026 HPL2-handyman contributors
 * GPL-3.0-or-later
 */

#ifndef LUX_VITA_DEV_LINK_VIEW_POLICY_H
#define LUX_VITA_DEV_LINK_VIEW_POLICY_H

#include <cerrno>
#include <cmath>
#include <cstdlib>
#include <string>

struct cLuxVitaDevLinkViewRequest
{
	cLuxVitaDevLinkViewRequest()
		: mfFeetX(0.0f), mfFeetY(0.0f), mfFeetZ(0.0f), mfYaw(0.0f),
		  mfPitch(0.0f), mfRoll(0.0f), mfFOV(0.0f), mbHasRollAndFOV(false)
	{
	}

	float mfFeetX;
	float mfFeetY;
	float mfFeetZ;
	float mfYaw;
	float mfPitch;
	float mfRoll;
	float mfFOV;
	bool mbHasRollAndFOV;
};

inline bool LuxParseVitaDevLinkViewFloat(const std::string& asToken,
	float& afValue)
{
	if(asToken.empty() || asToken.size() > 32u) return false;
	std::size_t cursor = 0u;
	if(asToken[cursor] == '+' || asToken[cursor] == '-') ++cursor;
	bool hasDigit = false;
	while(cursor < asToken.size() && asToken[cursor] >= '0' &&
		asToken[cursor] <= '9')
	{
		hasDigit = true;
		++cursor;
	}
	if(cursor < asToken.size() && asToken[cursor] == '.')
	{
		++cursor;
		while(cursor < asToken.size() && asToken[cursor] >= '0' &&
			asToken[cursor] <= '9')
		{
			hasDigit = true;
			++cursor;
		}
	}
	if(!hasDigit) return false;
	if(cursor < asToken.size() &&
		(asToken[cursor] == 'e' || asToken[cursor] == 'E'))
	{
		++cursor;
		if(cursor < asToken.size() &&
			(asToken[cursor] == '+' || asToken[cursor] == '-'))
		{
			++cursor;
		}
		const std::size_t exponentStart = cursor;
		while(cursor < asToken.size() && asToken[cursor] >= '0' &&
			asToken[cursor] <= '9')
		{
			++cursor;
		}
		if(cursor == exponentStart) return false;
	}
	if(cursor != asToken.size()) return false;

	errno = 0;
	char* end = NULL;
	const float value = std::strtof(asToken.c_str(), &end);
	if(end == asToken.c_str() || *end != '\0' || errno == ERANGE ||
		!std::isfinite(value))
	{
		return false;
	}
	afValue = value;
	return true;
}

inline bool LuxParseVitaDevLinkViewCommand(const std::string& asCommand,
	cLuxVitaDevLinkViewRequest& aRequest)
{
	static const char kPrefix[] = "SETVIEW ";
	static const float kMaximumPositionMagnitude = 10000.0f;
	static const float kMaximumYawOrRollMagnitude = 12.566371f;
	// cLuxPlayer constrains pitch to ±70 degrees. Reject values that the
	// camera would silently clamp so a replayed pose matches its telemetry.
	static const float kMaximumPitchMagnitude = 1.221731f;
	static const float kMinimumFOV = 0.1f;
	static const float kMaximumFOV = 3.0f;
	if(asCommand.compare(0, sizeof(kPrefix) - 1u, kPrefix) != 0)
		return false;

	float values[7] = { 0.0f };
	unsigned int count = 0;
	std::size_t cursor = sizeof(kPrefix) - 1u;
	while(cursor < asCommand.size())
	{
		// The PC companion emits single ASCII spaces. Accept repeated spaces for
		// hand-entered diagnostics, but reject other whitespace/control bytes.
		while(cursor < asCommand.size() && asCommand[cursor] == ' ') ++cursor;
		if(cursor == asCommand.size()) break;
		if(count >= 7u) return false;
		const std::size_t start = cursor;
		while(cursor < asCommand.size() && asCommand[cursor] != ' ')
		{
			const unsigned char c = static_cast<unsigned char>(asCommand[cursor]);
			if(c < 0x21u || c > 0x7Eu) return false;
			++cursor;
		}
		if(!LuxParseVitaDevLinkViewFloat(
			asCommand.substr(start, cursor - start), values[count]))
		{
			return false;
		}
		++count;
	}
	if(count != 5u && count != 7u) return false;

	if(std::fabs(values[0]) > kMaximumPositionMagnitude ||
		std::fabs(values[1]) > kMaximumPositionMagnitude ||
		std::fabs(values[2]) > kMaximumPositionMagnitude ||
		std::fabs(values[3]) > kMaximumYawOrRollMagnitude ||
		std::fabs(values[4]) > kMaximumPitchMagnitude)
	{
		return false;
	}
	if(count == 7u &&
		(std::fabs(values[5]) > kMaximumYawOrRollMagnitude ||
		 values[6] < kMinimumFOV || values[6] > kMaximumFOV))
	{
		return false;
	}

	aRequest.mfFeetX = values[0];
	aRequest.mfFeetY = values[1];
	aRequest.mfFeetZ = values[2];
	aRequest.mfYaw = values[3];
	aRequest.mfPitch = values[4];
	aRequest.mfRoll = count == 7u ? values[5] : 0.0f;
	aRequest.mfFOV = count == 7u ? values[6] : 0.0f;
	aRequest.mbHasRollAndFOV = count == 7u;
	return true;
}

#endif // LUX_VITA_DEV_LINK_VIEW_POLICY_H
