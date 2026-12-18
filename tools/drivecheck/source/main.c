/*
 * drivecheck: report whether this Wii's disc drive can read non-Nintendo DVDs.
 *
 * Uses the same path as MPlayer CE's disc support with current libogc:
 * AHBPROT (granted by HBC via <ahb_access/>) + libdi. Results are shown on
 * screen and written to sd:/apps/drivecheck/drive_info.txt.
 */
#include <gccore.h>
#include <wiiuse/wpad.h>
#include <di/di.h>
#include <fat.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <unistd.h>

extern u32 __di_check_ahbprot(void);

static FILE *logf = NULL;

#define OUT(...) do { printf(__VA_ARGS__); if (logf) { fprintf(logf, __VA_ARGS__); fflush(logf); } } while (0)

/* Returns true for A / Start, false for HOME / B. */
static bool wait_button(void)
{
	for (;;) {
		WPAD_ScanPads();
		PAD_ScanPads();
		u32 w = WPAD_ButtonsDown(0);
		u32 g = PAD_ButtonsDown(0);

		if ((w & (WPAD_BUTTON_A | WPAD_CLASSIC_BUTTON_A)) || (g & (PAD_BUTTON_A | PAD_BUTTON_START)))
			return true;
		if ((w & (WPAD_BUTTON_HOME | WPAD_BUTTON_B | WPAD_CLASSIC_BUTTON_HOME)) || (g & PAD_BUTTON_B))
			return false;

		VIDEO_WaitVSync();
	}
}

static void print_di_error(void)
{
	uint32_t err = 0;

	if (DI_GetError(&err) == 0)
		OUT("  Drive error code: 0x%08X\n", err);
}

static void print_status(void)
{
	int s = DI_GetStatus();

	OUT("  Status: 0x%02X%s%s%s%s%s\n", s,
		(s & DVD_READY)   ? " READY"   : "",
		(s & DVD_INIT)    ? " INIT"    : "",
		(s & DVD_NO_DISC) ? " NO_DISC" : "",
		(s & DVD_UNKNOWN) ? " UNKNOWN" : "",
		(s & DVD_D0) ? " D0" : (s & DVD_A8) ? " A8" : "");
}

static void run_checks(void)
{
	DI_DriveID id ATTRIBUTE_ALIGN(32);
	int ret;

	OUT("IOS: %d (rev %d)\n", IOS_GetVersion(), IOS_GetRevision());

	if (!__di_check_ahbprot()) {
		OUT("AHBPROT disabled: NO\n\n");
		OUT("No hardware access, so the drive can't be tested.\n");
		OUT("Launch this from the Homebrew Channel (1.0.7 or newer);\n");
		OUT("meta.xml must contain <ahb_access />.\n");
		return;
	}
	OUT("AHBPROT disabled: yes\n");

	ret = DI_Init();
	if (ret < 0) {
		OUT("DI_Init failed: %d\n", ret);
		return;
	}

	ret = DI_Identify(&id);
	if (ret == 0)
		OUT("Drive: rev 0x%04X, device code 0x%04X, release date 0x%08X\n",
			id.rev, id.dev_code, id.rel_date);
	else
		OUT("Drive: DI_Identify failed (%d)\n", ret);

	printf("\nInsert a movie DVD (or a burned data DVD), wait for it\n");
	printf("to settle, then press A.  HOME skips the read test.\n");
	if (!wait_button()) {
		OUT("\nRead test skipped.\n");
		return;
	}

	OUT("\n--- Read test ---\n");

	if (!__io_wiidvd.isInserted()) {
		OUT("No disc detected in the drive.\n");
		return;
	}

	OUT("Disc detected, spinning up (can take ~15s)...\n");
	if (!__io_wiidvd.startup()) {
		OUT("RESULT: the drive could NOT mount this disc.\n");
		print_status();
		print_di_error();
		OUT("If this was a movie DVD or DVD-R, this drive does not\n");
		OUT("support non-Nintendo DVDs: DVD playback is not possible.\n");
		return;
	}
	print_status();

	u8 *buf = memalign(32, 2048);
	if (!buf) {
		OUT("Out of memory\n");
		return;
	}

	/* Sector 16 holds the ISO9660 primary volume descriptor ("\1CD001") on
	 * data discs and on DVD-Video's UDF bridge filesystem. */
	ret = DI_ReadDVD(buf, 1, 16);
	if (ret != 0) {
		OUT("RESULT: mounted, but reading data FAILED (%d).\n", ret);
		print_status();
		print_di_error();
		OUT("This drive refuses non-Nintendo DVD reads: DVD playback\n");
		OUT("is not possible on this console.\n");
		free(buf);
		return;
	}

	print_status();
	OUT("Sector 16: %02X %02X %02X %02X %02X %02X  \"%.5s\"\n",
		buf[0], buf[1], buf[2], buf[3], buf[4], buf[5], (char *)buf + 1);

	if (!memcmp(buf + 1, "CD001", 5)) {
		char label[33];

		memcpy(label, buf + 40, 32);
		label[32] = 0;
		for (int i = 31; i >= 0 && label[i] == ' '; i--)
			label[i] = 0;

		OUT("Volume label: \"%s\"\n", label);
		OUT("RESULT: this drive CAN read DVDs. MPlayer DVD support\n");
		OUT("should work with the AHBPROT fix.\n");
	} else {
		OUT("RESULT: read succeeded but no ISO9660 header was found.\n");
		OUT("The drive returned data; the disc format may be unusual.\n");
	}

	free(buf);
}

int main(int argc, char **argv)
{
	VIDEO_Init();
	WPAD_Init();
	PAD_Init();

	GXRModeObj *rmode = VIDEO_GetPreferredMode(NULL);
	void *xfb = MEM_K0_TO_K1(SYS_AllocateFramebuffer(rmode));

	console_init(xfb, 20, 20, rmode->fbWidth, rmode->xfbHeight, rmode->fbWidth * VI_DISPLAY_PIX_SZ);
	VIDEO_Configure(rmode);
	VIDEO_SetNextFramebuffer(xfb);
	VIDEO_ClearFrameBuffer(rmode, xfb, COLOR_BLACK);
	VIDEO_SetBlack(false);
	VIDEO_Flush();
	VIDEO_WaitVSync();
	if (rmode->viTVMode & VI_NON_INTERLACE)
		VIDEO_WaitVSync();

	printf("\x1b[2;0H");
	printf("Wii DVD drive check\n===================\n\n");

	if (fatInitDefault())
		logf = fopen("sd:/apps/drivecheck/drive_info.txt", "w");
	if (!logf)
		printf("(SD card not available: results will not be saved)\n\n");

	run_checks();

	if (logf) {
		fclose(logf);
		logf = NULL;
		printf("\nSaved to sd:/apps/drivecheck/drive_info.txt\n");
	}

	printf("\nPress A or HOME to return to the Homebrew Channel.\n");
	wait_button();

	DI_Close();
	return 0;
}
