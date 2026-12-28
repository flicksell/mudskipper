#pragma once

// Plays a tone of this pitch for a tenth of a second through the sound engine, into memory instead
// of a loudspeaker, and gives the loudest sample (0 to 1).
float loudest_sample_of_tone(double hertz);
