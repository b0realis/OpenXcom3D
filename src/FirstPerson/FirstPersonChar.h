#pragma once

namespace OpenXcom
{
// Preserve part of the original hue while reducing its luminance. Both the scene and inventory
// map the resulting RGB back into the active battle palette, keeping index zero transparent.
inline float charredChannel(float channel, float luminance)
{
	return (channel * 0.35f + luminance * 0.65f) * 0.60f;
}
}
