/* KernelExEx WDM toolchain: the KS and media GUIDs (KSCATEGORY_*, KSDATAFORMAT_*,
 * KSNODETYPE_*, KSAUDFNAME_*, KSPROPSETID_*...) as data. Microsoft's DDK ships them in a
 * static library; mingw-w64's headers only declare them. Defining DEFINE_GUIDEX first (as
 * ksguid.h does) makes every DEFINE_GUIDSTRUCT a definition. Linked into WDM drivers
 * that use them; the unused ones are dropped (selectany, --gc-sections). GPLv2. */
#define STATICGUIDOF(guid) STATIC_##guid
#define DEFINE_GUIDEX(name) const GUID __declspec(selectany) name = { STATICGUIDOF(name) }
/* mmreg.h and ksmedia.h both define three of them; mmreg.h skips its copy when the
 * STATIC_ macro exists (these are ksmedia.h's definitions, token for token) */
#define STATIC_KSDATAFORMAT_SUBTYPE_PCM \
	DEFINE_WAVEFORMATEX_GUID(WAVE_FORMAT_PCM)
#define STATIC_KSDATAFORMAT_SUBTYPE_IEEE_FLOAT \
	DEFINE_WAVEFORMATEX_GUID(WAVE_FORMAT_IEEE_FLOAT)
#define STATIC_KSDATAFORMAT_SUBTYPE_WAVEFORMATEX \
	0x00000000,0x0000,0x0010,0x80,0x00,0x00,0xaa,0x00,0x38,0x9b,0x71
#include <portcls.h>
#include <ksmedia.h>
