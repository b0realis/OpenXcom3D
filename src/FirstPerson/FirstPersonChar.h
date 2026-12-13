#pragma once

namespace OpenXcom
{
// Visual treatment of a fatal shot. Dissolve is the overkill variant of
// Acid. None of these effects decides whether OXCE creates a corpse.
enum class CorpseEffect { Normal, Acid, Dissolve, Electric };

// Preserve part of the original hue while reducing its luminance. Both the scene and inventory
// map the resulting RGB back into the active battle palette, keeping index zero transparent.
inline float charredChannel(float channel, float luminance)
{
	return (channel * 0.35f + luminance * 0.65f) * 0.60f;
}
}
