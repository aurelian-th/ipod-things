# FLAC Playback

Native lossless FLAC audio playback for RevisionOS (OSOS 2.0.5).

- Supports 4-24 bit, 1-8 channel, 8-192 kHz FLAC streams.
- Decimates sample rates above 48 kHz (88.2/96 kHz via 64-tap 2x FIR; 176.4/192 kHz via 128-tap 4x FIR).
- Requantizes >16-bit and decimated streams to 16-bit using 9-tap error-feedback noise-shaped TPDF dither at 44.1/48 kHz (or flat TPDF, configurable under extension settings).
- Passes 16-bit <= 48 kHz streams through bit-exact.
- Supports SEEKTABLE binary search and frame-header bisection seeking.

Decoder core (`rbflac*`), folded FIR decimator (`rbfir*`), and noise-shaper (`nsdither.h`) are adapted from Rockbox `libffmpegFLAC` and `BlackAndBlue95/IpodOS-Research`.
