/* Minimal AmigaOS definitions for the Inside port.
 * Structure layouts follow the NDK 3.x headers (m68k, 2-byte alignment for
 * 32-bit members, which is what m68k-linux-gnu-gcc uses as well). Only the
 * members the port touches are named; the rest is padding. */
#ifndef AMIGA_H
#define AMIGA_H

typedef unsigned char UBYTE;  typedef signed char BYTE;
typedef unsigned short UWORD; typedef signed short WORD;
typedef unsigned long ULONG;  typedef signed long LONG;
typedef void *APTR; typedef const void *CONST_APTR;
typedef const char *CONST_STRPTR; typedef char *STRPTR;
typedef short BOOL; typedef long BPTR; typedef UBYTE *PLANEPTR;
#ifndef NULL
#define NULL ((void *)0)
#endif
#define TRUE 1
#define FALSE 0

#define TAG_DONE 0UL
#define TAG_END  0UL
#define TAG_USER 0x80000000UL
struct TagItem { ULONG ti_Tag; ULONG ti_Data; };

struct Library;
struct Device;
struct Unit;
struct Node { struct Node *ln_Succ, *ln_Pred; UBYTE ln_Type; BYTE ln_Pri; char *ln_Name; };
struct List { struct Node *lh_Head, *lh_Tail, *lh_TailPred; UBYTE lh_Type; UBYTE l_pad; };
struct MsgPort { struct Node mp_Node; UBYTE mp_Flags; UBYTE mp_SigBit; void *mp_SigTask; struct List mp_MsgList; };
struct Message { struct Node mn_Node; struct MsgPort *mn_ReplyPort; UWORD mn_Length; };
struct IORequest { struct Message io_Message; struct Device *io_Device; struct Unit *io_Unit;
                   UWORD io_Command; UBYTE io_Flags; BYTE io_Error; };
struct Task { UBYTE tc_pad[92]; };
struct Process { struct Task pr_Task; struct MsgPort pr_MsgPort; UBYTE pr_pad[172 - 92 - 34]; BPTR pr_CLI; };

#define MEMF_ANY    0UL
#define MEMF_PUBLIC (1UL << 0)
#define MEMF_CHIP   (1UL << 1)
#define MEMF_FAST   (1UL << 2)
#define MEMF_CLEAR  (1UL << 16)

#define MODE_OLDFILE 1005
#define MODE_NEWFILE 1006
#define OFFSET_BEGINNING (-1)
#define OFFSET_END 1

#define SIGBREAKF_CTRL_C (1UL << 12)

/* graphics */
struct BitMap { UWORD BytesPerRow; UWORD Rows; UBYTE Flags; UBYTE Depth; UWORD pad; PLANEPTR Planes[8]; };
struct RastPort { APTR Layer; struct BitMap *BitMap; UBYTE rp_pad[100 - 8]; };
struct RasInfo { struct RasInfo *Next; struct BitMap *BitMap; WORD RxOffset, RyOffset; };
struct ViewPort { UBYTE vp_pad[36]; struct RasInfo *RasInfo; };
struct Interrupt { struct Node is_Node; APTR is_Data; void (*is_Code)(void); };
#define BMA_HEIGHT 0
#define BMA_DEPTH  4
#define BMA_WIDTH  8
#define BMA_FLAGS  12
#define BMF_CLEAR       (1UL << 0)
#define BMF_DISPLAYABLE (1UL << 1)
#define BMF_INTERLEAVED (1UL << 2)
#define BMF_STANDARD    (1UL << 3)
#define BMF_MINPLANES   (1UL << 4)
#define INVALID_ID      (~0UL)
#define DEFAULT_MONITOR_ID 0x00000000UL
#define NTSC_MONITOR_ID    0x00011000UL
#define PAL_MONITOR_ID     0x00021000UL
#define LORES_KEY          0x00000000UL
#define BIDTAG_Dummy        (TAG_USER + 0)
#define BIDTAG_DIPFMustHave (BIDTAG_Dummy + 1)
#define BIDTAG_DIPFMustNotHave (BIDTAG_Dummy + 2)
#define BIDTAG_ViewPort     (BIDTAG_Dummy + 3)
#define BIDTAG_NominalWidth (BIDTAG_Dummy + 4)
#define BIDTAG_NominalHeight (BIDTAG_Dummy + 5)
#define BIDTAG_DesiredWidth (BIDTAG_Dummy + 6)
#define BIDTAG_DesiredHeight (BIDTAG_Dummy + 7)
#define BIDTAG_Depth        (BIDTAG_Dummy + 8)
#define BIDTAG_MonitorID    (BIDTAG_Dummy + 9)
#define BIDTAG_SourceID     (BIDTAG_Dummy + 10)
#define BIDTAG_RedBits      (BIDTAG_Dummy + 11)
#define BIDTAG_GreenBits    (BIDTAG_Dummy + 12)
#define BIDTAG_BlueBits     (BIDTAG_Dummy + 13)

/* intuition */
struct Screen { UBYTE s_pad0[12]; WORD Width, Height; UBYTE s_pad1[44 - 16];
                struct ViewPort ViewPort; UBYTE s_pad2[84 - 44 - 40];
                struct RastPort RastPort; };
struct Window { UBYTE w_pad0[46]; struct Screen *WScreen; struct RastPort *RPort;
                UBYTE w_pad1[86 - 54]; struct MsgPort *UserPort; };
struct IntuiMessage { struct Message ExecMessage; ULONG Class; UWORD Code; UWORD Qualifier; APTR IAddress; };
struct DBufInfo { APTR dbi_Link1; ULONG dbi_Count1; struct Message dbi_SafeMessage; APTR dbi_UserData1;
                  APTR dbi_Link2; ULONG dbi_Count2; struct Message dbi_DispMessage; APTR dbi_UserData2;
                  ULONG dbi_MatchLong; APTR dbi_CopPtr1, dbi_CopPtr2, dbi_CopPtr3; UWORD dbi_BeamPos1, dbi_BeamPos2; };
struct ScreenBuffer { struct BitMap *sb_BitMap; struct DBufInfo *sb_DBufInfo; };
struct NewScreen; struct NewWindow;
#define SB_SCREEN_BITMAP 1
#define SB_COPY_BITMAP   2
#define CUSTOMSCREEN 0x000F
#define SA_Dummy      (TAG_USER + 32)
#define SA_Left       (SA_Dummy + 1)
#define SA_Top        (SA_Dummy + 2)
#define SA_Width      (SA_Dummy + 3)
#define SA_Height     (SA_Dummy + 4)
#define SA_Depth      (SA_Dummy + 5)
#define SA_Title      (SA_Dummy + 8)
#define SA_Type       (SA_Dummy + 13)
#define SA_BitMap     (SA_Dummy + 14)
#define SA_DisplayID  (SA_Dummy + 18)
#define SA_Overscan   (SA_Dummy + 20)
#define SA_ShowTitle  (SA_Dummy + 22)
#define SA_Behind     (SA_Dummy + 23)
#define SA_Quiet      (SA_Dummy + 24)
#define SA_AutoScroll (SA_Dummy + 25)
#define SA_Pens       (SA_Dummy + 26)
#define SA_Draggable  (SA_Dummy + 30)
#define SA_Exclusive  (SA_Dummy + 31)
#define SA_Interleaved (SA_Dummy + 34)
#define SA_Colors32   (SA_Dummy + 35)
#define WA_Dummy      (TAG_USER + 99)
#define WA_Left       (WA_Dummy + 1)
#define WA_Top        (WA_Dummy + 2)
#define WA_Width      (WA_Dummy + 3)
#define WA_Height     (WA_Dummy + 4)
#define WA_IDCMP      (WA_Dummy + 7)
#define WA_Flags      (WA_Dummy + 8)
#define WA_CustomScreen (WA_Dummy + 13)
#define WA_NoCareRefresh (WA_Dummy + 36)
#define WA_Borderless (WA_Dummy + 37)
#define WA_Activate   (WA_Dummy + 38)
#define WA_RMBTrap    (WA_Dummy + 39)
#define WA_SimpleRefresh (WA_Dummy + 41)
#define WA_Backdrop   (WA_Dummy + 34)
#define IDCMP_MOUSEBUTTONS (1UL << 3)
#define IDCMP_RAWKEY       (1UL << 10)
#define SELECTDOWN 0x68
#define RAWKEY_ESC 0x45

/* cybergraphics */
#define CYBRIDATTR_PIXFMT  0x80000001UL
#define CYBRIDATTR_WIDTH   0x80000002UL
#define CYBRIDATTR_HEIGHT  0x80000003UL
#define CYBRIDATTR_DEPTH   0x80000004UL
#define CYBRMATTR_ISCYBERGFX 0x80000008UL
#define CYBRBIDTG_Depth         (TAG_USER + 0x50000)
#define CYBRBIDTG_NominalWidth  (TAG_USER + 0x50001)
#define CYBRBIDTG_NominalHeight (TAG_USER + 0x50002)
#define CYBRBIDTG_MonitorID     (TAG_USER + 0x50003)
#define LBMI_WIDTH       0x84001001UL
#define LBMI_HEIGHT      0x84001002UL
#define LBMI_DEPTH       0x84001003UL
#define LBMI_PIXFMT      0x84001004UL
#define LBMI_BYTESPERPIX 0x84001005UL
#define LBMI_BYTESPERROW 0x84001006UL
#define LBMI_BASEADDRESS 0x84001007UL
#define PIXFMT_LUT8 0
#define RECTFMT_LUT8 3

/* picasso96 */
#define P96BIDTAG_Dummy          (TAG_USER + 96)
#define P96BIDTAG_FormatsAllowed (P96BIDTAG_Dummy + 1)
#define P96BIDTAG_NominalWidth   (P96BIDTAG_Dummy + 3)
#define P96BIDTAG_NominalHeight  (P96BIDTAG_Dummy + 4)
#define P96BIDTAG_Depth          (P96BIDTAG_Dummy + 5)
#define P96BMA_MEMORY       3
#define P96BMA_BYTESPERROW  4
#define P96BMA_ISP96        8
#define P96IDA_WIDTH  0
#define P96IDA_HEIGHT 1
#define P96IDA_DEPTH  2
#define P96IDA_RGBFORMAT 5
#define P96IDA_ISP96  6
#define RGBFB_CLUT 1
#define RGBFF_CLUT (1UL << 1)

/* AHI */
struct AHIAudioCtrl { APTR ahiac_UserData; };
struct AHIAudioModeRequester { ULONG ahiam_AudioID; ULONG ahiam_MixFreq; };
struct AHIRequest { struct IORequest ahir_Std; ULONG io_Actual, io_Length; APTR io_Data; ULONG io_Offset;
                    UWORD ahir_Version; UWORD ahir_Pad1; ULONG ahir_Private[2]; ULONG ahir_Type; ULONG ahir_Frequency;
                    LONG ahir_Volume; LONG ahir_Position; struct AHIRequest *ahir_Link; };
struct RenderInfo { APTR Memory; WORD BytesPerRow; WORD pad; ULONG RGBFormat; };
struct AHISampleInfo { ULONG ahisi_Type; APTR ahisi_Address; ULONG ahisi_Length; };
struct Hook { struct Node *h_MinNode_Succ, *h_MinNode_Pred; ULONG (*h_Entry)(void); ULONG (*h_SubEntry)(void); APTR h_Data; };
#define AHI_TagBase  TAG_USER
#define AHIA_AudioID   (AHI_TagBase + 1)
#define AHIA_MixFreq   (AHI_TagBase + 2)
#define AHIA_Channels  (AHI_TagBase + 3)
#define AHIA_Sounds    (AHI_TagBase + 4)
#define AHIA_SoundFunc (AHI_TagBase + 5)
#define AHIA_PlayerFunc (AHI_TagBase + 6)
#define AHIA_PlayerFreq (AHI_TagBase + 7)
#define AHIA_MinPlayerFreq (AHI_TagBase + 8)
#define AHIA_MaxPlayerFreq (AHI_TagBase + 9)
#define AHIA_UserData  (AHI_TagBase + 11)
#define AHIC_Play      (AHI_TagBase + 80)
#define AHIR_TitleText    (AHI_TagBase + 222)
#define AHIR_PositiveText (AHI_TagBase + 223)
#define AHIR_NegativeText (AHI_TagBase + 224)
#define AHIR_InitialAudioID (AHI_TagBase + 244)
#define AHIR_InitialMixFreq (AHI_TagBase + 245)
#define AHIR_DoMixFreq    (AHI_TagBase + 260)
#define AHIR_DoDefaultMode (AHI_TagBase + 261)
#define AHI_DEFAULT_ID   0x00000000UL
#define AHI_DEFAULT_FREQ 0UL
#define AHI_INVALID_ID   (~0UL)
#define AHI_NOSOUND      0xffff
#define AHIST_M8S   0UL
#define AHIST_S8S   2UL
#define AHIST_M16S  1UL
#define AHIST_S16S  3UL
#define CMD_WRITE   3
#define AHIST_SAMPLE 0UL
#define AHIST_DYNAMICSAMPLE 1UL
#define AHISF_IMM   (1UL << 0)
#define AHISF_NONE  0UL
#define AHIE_OK 0
#define AHI_UNITS 4

extern struct Library *SysBase, *DOSBase, *GfxBase, *IntuitionBase,
                      *CyberGfxBase, *P96Base, *AHIBase, *LowLevelBase, *AmiGUSBase, *TimerBase, *IconBase;

#include "inlines.h"

#endif
