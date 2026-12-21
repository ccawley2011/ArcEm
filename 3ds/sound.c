#if defined(SOUND_SUPPORT)

#include "../armdefs.h"
#include "../arch/sound.h"
#include "../arch/ControlPane.h"
#include "../arch/dbugsys.h"
#include "../arch/displaydev.h"

#include <3ds.h>

#define BLOCK_SIZE 256
#define BLOCK_COUNT 20

static ndspWaveBuf waveBuf[BLOCK_COUNT];
static SoundFrame *waveBuffer;
static uint_least8_t fillBlock;

SoundFrame *Sound_GetHostBuffer(size_t *destavail)
{
	*destavail = BLOCK_SIZE;
	if (waveBuf[fillBlock].status == NDSP_WBUF_DONE)
		return (void *)waveBuf[fillBlock].data_pcm16;
	else
		return NULL;
}

void Sound_HostBuffered(SoundFrame *buffer,size_t numFrames)
{
	waveBuf[fillBlock].data_vaddr = buffer;
	waveBuf[fillBlock].nsamples = numFrames;
	ndspChnWaveBufAdd(0, &waveBuf[fillBlock]);
	fillBlock = (fillBlock + 1) % BLOCK_COUNT;
}

bool
Sound_InitHost(ARMul_State *state)
{
	uint_fast8_t i;

	UNUSED_VAR(state);

	if (R_FAILED(ndspInit())) {
		ControlPane_Error(false,"DSP initialisation failed!\n");
		return false;
	}

	if((waveBuffer = linearAlloc(BLOCK_SIZE * BLOCK_COUNT * sizeof(SoundFrame))) == NULL) {
		ControlPane_Error(false,"Memory allocation error\n");
		ndspExit();
		return false;
	}

	fillBlock = 0;
	for(i = 0; i < BLOCK_COUNT; i++) {
		waveBuf[i].data_vaddr = waveBuffer + (BLOCK_SIZE * i);
		waveBuf[i].nsamples = BLOCK_SIZE;
		waveBuf[i].status = NDSP_WBUF_DONE;
	}

	ndspChnSetInterp(0, NDSP_INTERP_LINEAR);
	ndspChnSetFormat(0, NDSP_FORMAT_STEREO_PCM16);

	/* TODO - Tweak these as necessary */
	eSound_StereoSense = Stereo_LeftRight;

	Sound_BatchSize = BLOCK_SIZE;

	Sound_HostRate = NDSP_SAMPLE_RATE * (1<<10);

	return true;
}

void
Sound_ShutdownHost(ARMul_State *state)
{
	UNUSED_VAR(state);

	ndspExit();

	linearFree(waveBuffer);
	waveBuffer = NULL;
}

#endif
