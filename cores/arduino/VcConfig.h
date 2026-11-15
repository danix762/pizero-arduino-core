#ifndef VC_CONFIG_H
#define VC_CONFIG_H

// Peripheral base of the SoC. 0x20000000 = BCM2835 (Pi 1 / Pi Zero).
#ifndef VC_PERIPHERAL_BASE
#define VC_PERIPHERAL_BASE 0x20000000u
#endif

// 1 = clean+invalidate the whole D-cache around every shared-memory access.
// This is what the working sketch did. It is safe but slow; leave it at 1
// until everything else is proven, then experiment.
#ifndef VC_SHM_FULL_FLUSH
#define VC_SHM_FULL_FLUSH 1
#endif

// Maximum number of VCHIQ services open at once (the bulk page-list area
// in the shared block has room for 4).
#ifndef VC_MAX_SERVICES
#define VC_MAX_SERVICES 4
#endif

// Number of MMAL buffers that can be registered at once (inputs + outputs).
#ifndef VC_MMAL_MAX_BUFFERS
#define VC_MMAL_MAX_BUFFERS 8
#endif

// Decoder input buffers (compressed data) and their size.
#ifndef VC_INPUT_BUFFERS
#define VC_INPUT_BUFFERS 4
#endif
#ifndef VC_INPUT_BUFFER_SIZE
#define VC_INPUT_BUFFER_SIZE 0x14000u
#endif

// Decoder output buffers (decoded frames, in GPU memory): capacity, and how many
// to ask for. Two is what the working sketch used.
#ifndef VC_OUTPUT_BUFFERS
#define VC_OUTPUT_BUFFERS 3
#endif
#ifndef VC_OUTPUT_BUFFERS_WANTED
#define VC_OUTPUT_BUFFERS_WANTED 2
#endif

// Frame rate used for pacing when neither the caller nor the stream gives one.
#ifndef VC_DEFAULT_FPS
#define VC_DEFAULT_FPS 30
#endif

#endif
