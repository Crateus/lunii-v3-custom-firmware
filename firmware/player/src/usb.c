/* Portage USB OTG_HS device (PHY FS intégré) — pile minimale polled.
 *   Jalon A : init cœur + soft-connect (USBRST/ENUMSPD vus).  [FAIT]
 *   Jalon B : EP0 + énumération (descripteurs device/config/strings) -> le PC
 *             reconnaît le périphérique. Descripteurs MSC d'emblée.
 *   Jalons C/D/E : BOT + SCSI + SD lecture/écriture.
 *
 * Matériel confirmé : OTG_HS @0x40040000, DM=PB14 DP=PB15 (AF12), VBUS=PB13,
 * 48 MHz via PLLQ. usb_poll() à appeler en boucle (pas d'interruptions).
 */
#include "stm32f730.h"
#include "usb.h"
#include "sdmmc2.h"

#define RCC_CR       REG32(0x40023800)
#define RCC_PLLCFGR  REG32(0x40023804)
#define RCC_CR_PLLON   (1u << 24)
#define RCC_CR_PLLRDY  (1u << 25)
#define RCC_AHB1ENR_OTGHSEN (1u << 29)

#define OTG          0x40040000u
#define OTG_GOTGCTL  REG32(OTG + 0x000)
#define OTG_GAHBCFG  REG32(OTG + 0x008)
#define OTG_GUSBCFG  REG32(OTG + 0x00C)
#define OTG_GRSTCTL  REG32(OTG + 0x010)
#define OTG_GINTSTS  REG32(OTG + 0x014)
#define OTG_GINTMSK  REG32(OTG + 0x018)
#define OTG_GRXSTSP  REG32(OTG + 0x020)
#define OTG_GRXFSIZ  REG32(OTG + 0x024)
#define OTG_DIEPTXF0 REG32(OTG + 0x028)
#define OTG_GCCFG    REG32(OTG + 0x038)
#define OTG_CID      REG32(OTG + 0x03C)
#define OTG_DIEPTXF(n) REG32(OTG + 0x104 + ((n)-1)*4)
#define OTG_DCFG     REG32(OTG + 0x800)
#define OTG_DCTL     REG32(OTG + 0x804)
#define OTG_DSTS     REG32(OTG + 0x808)
#define OTG_DIEPMSK  REG32(OTG + 0x810)
#define OTG_DOEPMSK  REG32(OTG + 0x814)
#define OTG_DAINTMSK REG32(OTG + 0x81C)
#define OTG_DIEPCTL(n)  REG32(OTG + 0x900 + (n)*0x20)
#define OTG_DIEPINT(n)  REG32(OTG + 0x908 + (n)*0x20)
#define OTG_DIEPTSIZ(n) REG32(OTG + 0x910 + (n)*0x20)
#define OTG_DTXFSTS(n)  REG32(OTG + 0x918 + (n)*0x20)
#define OTG_DOEPCTL(n)  REG32(OTG + 0xB00 + (n)*0x20)
#define OTG_DOEPINT(n)  REG32(OTG + 0xB08 + (n)*0x20)
#define OTG_DOEPTSIZ(n) REG32(OTG + 0xB10 + (n)*0x20)
#define OTG_PCGCCTL  REG32(OTG + 0xE00)
#define OTG_FIFO(n)  ((volatile uint32_t *)(OTG + 0x1000 + (n)*0x1000))

#define GUSBCFG_PHYSEL  (1u << 6)
#define GUSBCFG_FDMOD   (1u << 30)
#define GRSTCTL_CSRST   (1u << 0)
#define GRSTCTL_RXFFLSH (1u << 4)
#define GRSTCTL_TXFFLSH (1u << 5)
#define GRSTCTL_AHBIDL  (1u << 31)
#define GCCFG_PWRDWN    (1u << 16)
#define GCCFG_VBDEN     (1u << 21)
#define DCTL_SDIS       (1u << 1)
#define GINTSTS_USBRST  (1u << 12)
#define GINTSTS_ENUMDNE (1u << 13)
#define GINTSTS_RXFLVL  (1u << 4)
#define GINTSTS_OEPINT  (1u << 19)
#define GINTSTS_IEPINT  (1u << 18)
#define DEPCTL_EPENA    (1u << 31)
#define DEPCTL_CNAK     (1u << 26)
#define DEPCTL_SNAK     (1u << 27)
#define DEPCTL_USBAEP   (1u << 15)

extern void ost_system_delay_ms(uint32_t);

/* ---- descripteurs ---- */
static const uint8_t desc_device[18] = {
    18, 1, 0x00,0x02, 0,0,0, 64,
    0x83,0x04, 0x20,0x57,      /* VID 0x0483 (ST) / PID 0x5720 (MSC) */
    0x00,0x02, 1,2,3, 1
};
static const uint8_t desc_config[32] = {
    9, 2, 32,0, 1, 1, 0, 0x80, 50,              /* config : 1 interface, bus-powered, 100mA */
    9, 4, 0, 0, 2, 0x08,0x06,0x50, 0,           /* interface : MSC / SCSI / BOT */
    7, 5, 0x81, 0x02, 0x00,0x02, 0,             /* EP1 IN bulk 512 (HS) */
    7, 5, 0x01, 0x02, 0x00,0x02, 0              /* EP1 OUT bulk 512 (HS) */
};
static const uint8_t desc_lang[4] = { 4, 3, 0x09,0x04 };
static const uint8_t str_mfr[]  = { 16,3,'L',0,'u',0,'n',0,'i',0,'i',0,'R',0,'E',0 };
static const uint8_t str_prod[] = { 22,3,'O',0,'S',0,'T',0,' ',0,'P',0,'l',0,'a',0,'y',0,'e',0,'r',0 };
static const uint8_t str_ser[]  = { 10,3,'0',0,'0',0,'0',0,'1',0 };

/* ---- état EP0 ---- */
static const uint8_t *ep0_in_ptr;
static uint32_t ep0_in_len;
static uint8_t  set_addr_pending;
static uint32_t dbg_state;      /* lisible ST-Link : bitmap d'étapes atteintes */
static uint8_t  g_configured;
static uint8_t  g_setup[8];
static uint8_t  g_setup_ready;
/* compteurs de diagnostic */
static uint32_t g_n_rxflvl, g_last_grxstsp, g_n_oepint, g_last_doepint;
static uint32_t g_n_stup, g_last_setup, g_n_usbrst, g_n_iepint;
/* MSC (défini plus bas, utilisé par handle_setup/SET_CONFIG) */
static uint8_t  msc_enabled;
static void     ep1_arm_out(void);
/* journal d'énumération */
static uint32_t g_n_setup_pkt;           /* paquets SETUP bruts reçus (RXFLVL pktsts=6) */
static uint16_t g_log[16];               /* (addr<<12)|(bmReq<<4 n/a)… en fait (addr<<11)|(bReq) */
static uint8_t  g_log_i;

static void fifo_write(const uint8_t *src, uint32_t len)
{
    volatile uint32_t *fifo = OTG_FIFO(0);
    for (uint32_t i = 0; i < len; i += 4) {
        uint32_t w = 0;
        for (uint32_t b = 0; b < 4 && (i + b) < len; b++) w |= (uint32_t)src[i + b] << (8 * b);
        *fifo = w;
    }
}

/* envoie jusqu'à 64 o sur EP0 IN */
static void ep0_send_chunk(void)
{
    uint32_t n = ep0_in_len; if (n > 64) n = 64;
    OTG_DIEPTSIZ(0) = (1u << 19) | n;           /* PKTCNT=1, XFRSIZ=n */
    OTG_DIEPCTL(0) |= DEPCTL_EPENA | DEPCTL_CNAK;
    fifo_write(ep0_in_ptr, n);
    ep0_in_ptr += n; ep0_in_len -= n;
}

static void ep0_send(const uint8_t *p, uint32_t len, uint32_t wLength)
{
    if (len > wLength) len = wLength;
    ep0_in_ptr = p; ep0_in_len = len;
    ep0_send_chunk();
}

static void ep0_send_zlp(void)
{
    ep0_in_ptr = 0; ep0_in_len = 0;
    OTG_DIEPTSIZ(0) = (1u << 19) | 0;
    OTG_DIEPCTL(0) |= DEPCTL_EPENA | DEPCTL_CNAK;
}

static void ep0_prepare_setup(void)
{
    /* arme la réception de 1 à 3 paquets SETUP de 8 o */
    OTG_DOEPTSIZ(0) = (3u << 29) | (1u << 19) | 24;
    OTG_DOEPCTL(0) |= DEPCTL_EPENA | DEPCTL_CNAK;
}

static void handle_setup(const uint8_t *s)
{
    uint8_t  bmReq = s[0], bReq = s[1];
    uint16_t wVal = s[2] | (s[3] << 8);
    uint16_t wLen = s[6] | (s[7] << 8);
    dbg_state |= (1u << 2);
    g_last_setup = s[0] | (s[1] << 8) | (s[2] << 16) | (s[3] << 24);
    g_log[g_log_i & 15u] = (uint16_t)((((OTG_DCFG >> 4) & 0x7Fu) << 8) | bReq);
    g_log_i++;

    if ((bmReq & 0x60) == 0) {                  /* requêtes standard */
        switch (bReq) {
        case 6: {                                /* GET_DESCRIPTOR */
            uint8_t type = wVal >> 8, idx = wVal & 0xFF;
            if (type == 1) ep0_send(desc_device, sizeof(desc_device), wLen);
            else if (type == 2) ep0_send(desc_config, sizeof(desc_config), wLen);
            else if (type == 3) {
                const uint8_t *p = desc_lang; uint32_t l = sizeof(desc_lang);
                if (idx == 1) { p = str_mfr; l = sizeof(str_mfr); }
                else if (idx == 2) { p = str_prod; l = sizeof(str_prod); }
                else if (idx == 3) { p = str_ser; l = sizeof(str_ser); }
                ep0_send(p, l, wLen);
            } else ep0_send_zlp();
            dbg_state |= (1u << 3);
            break;
        }
        case 5:                                  /* SET_ADDRESS : écrire DCFG IMMÉDIATEMENT
                                                    (méthode ST), puis ZLP de statut */
            OTG_DCFG = (OTG_DCFG & ~(0x7Fu << 4)) | ((uint32_t)(wVal & 0x7F) << 4);
            set_addr_pending = 0;
            ep0_send_zlp();
            dbg_state |= (1u << 4) | (1u << 6);
            break;
        case 9:                                  /* SET_CONFIGURATION */
            g_configured = 1;
            /* ouvre EP1 IN bulk 512 (TxFIFO#1), arme EP1 OUT pour le 1er CBW */
            OTG_DIEPCTL(1) = DEPCTL_USBAEP | (2u << 18) | (1u << 22) | 512u | DEPCTL_SNAK;
            msc_enabled = 1;
            ep1_arm_out();
            ep0_send_zlp();
            dbg_state |= (1u << 5);
            break;
        case 0:                                  /* GET_STATUS */
            { static const uint8_t z[2] = {0,0}; ep0_send(z, 2, wLen); }
            break;
        default:
            ep0_send_zlp();
            break;
        }
    } else {
        ep0_send_zlp();                          /* classe/vendor : jalon D */
    }
}

/* ======================= MSC Bulk-Only Transport (BOT) ======================= */
/* EP1 IN/OUT bulk 512. Modèle synchrone (polling) : quand un CBW complet arrive
 * sur EP1 OUT, on exécute la commande SCSI (phase data incluse) puis le CSW,
 * puis on ré-arme EP1 OUT. LECTURE SEULE + protégé en écriture (carte DRM). */
#define MSC_CBW_SIG  0x43425355u
#define MSC_CSW_SIG  0x53425355u

static uint8_t  msc_outbuf[512];          /* data OUT (CBW 31 o, ou bloc write 512) */
static uint32_t msc_outlen;               /* octets accumulés dans msc_outbuf */
static uint8_t  msc_blk[512];             /* tampon bloc SD */
static uint32_t msc_tag;
static uint32_t msc_dlen;                 /* dCBWDataTransferLength */
static uint8_t  msc_status;               /* 0 good, 1 fail */
static uint32_t msc_residue;
/* sense pour REQUEST SENSE (jalon diag) */
static uint8_t  msc_skey, msc_asc, msc_ascq;
/* diag MSC */
static uint32_t msc_n_cbw, msc_last_op, msc_n_read, msc_last_sd_err, msc_n_write;
/* phase d'écriture (WRITE10) */
static uint8_t  msc_phase;                /* 0 = attend CBW, 1 = attend data WRITE */
static uint32_t msc_wlba, msc_wblocks;
/* écriture autorisée ? par défaut NON (carte DRM protégée). -DMSC_WRITABLE pour activer. */
#ifdef MSC_WRITABLE
static uint8_t  msc_writable = 1;
#else
static uint8_t  msc_writable = 0;
#endif

static void ep1_arm_out(void)
{
    msc_outlen = 0;
    OTG_DOEPINT(1) = 0xFFFFFFFFu;
    OTG_DOEPTSIZ(1) = (1u << 19) | 512u;                 /* 1 paquet, <=512 o */
    OTG_DOEPCTL(1) = DEPCTL_USBAEP | (2u << 18) | 512u | DEPCTL_EPENA | DEPCTL_CNAK;
}

/* envoie UN paquet (<=512 o) sur EP1 IN, bloquant jusqu'au XFRC */
static void ep1_tx_packet(const uint8_t *p, uint32_t len)
{
    OTG_DIEPTSIZ(1) = (1u << 19) | len;                  /* PKTCNT=1, XFRSIZ=len */
    OTG_DIEPCTL(1) |= DEPCTL_EPENA | DEPCTL_CNAK;
    volatile uint32_t *fifo = OTG_FIFO(1);
    uint32_t words = (len + 3u) / 4u;
    uint32_t guard = 2000000u;
    while (OTG_DTXFSTS(1) < words && --guard) { }        /* attend la place FIFO TX */
    for (uint32_t i = 0; i < len; i += 4) {
        uint32_t w = 0;
        for (uint32_t b = 0; b < 4u && (i + b) < len; b++) w |= (uint32_t)p[i + b] << (8 * b);
        *fifo = w;
    }
    guard = 2000000u;
    while (!(OTG_DIEPINT(1) & 1u) && --guard) { }         /* attend XFRC */
    OTG_DIEPINT(1) = 1u;
}

/* envoie len octets sur EP1 IN, fragmenté en paquets de 512 */
static void ep1_tx_data(const uint8_t *p, uint32_t len)
{
    while (len > 512u) { ep1_tx_packet(p, 512u); p += 512u; len -= 512u; }
    ep1_tx_packet(p, len);                                /* dernier (court ou plein) */
}

static void msc_set_sense(uint8_t key, uint8_t asc, uint8_t ascq)
{
    msc_skey = key; msc_asc = asc; msc_ascq = ascq;
}

static void msc_send_csw(void)
{
    uint8_t csw[13];
    csw[0]=0x55; csw[1]=0x53; csw[2]=0x42; csw[3]=0x53;   /* "USBS" */
    csw[4]=msc_tag; csw[5]=msc_tag>>8; csw[6]=msc_tag>>16; csw[7]=msc_tag>>24;
    csw[8]=msc_residue; csw[9]=msc_residue>>8; csw[10]=msc_residue>>16; csw[11]=msc_residue>>24;
    csw[12]=msc_status;
    ep1_tx_packet(csw, 13);
}

static const uint8_t msc_inquiry[36] = {
    0x00,            /* périphérique à accès direct, connecté */
    0x80,            /* RMB=1 (amovible) */
    0x04,            /* version SPC-2 */
    0x02,            /* format de réponse 2 */
    31,              /* longueur additionnelle */
    0,0,0,
    'L','u','n','i','i','R','E',' ',                      /* vendor (8) */
    'O','S','T',' ','P','l','a','y','e','r',' ',' ',' ',' ',' ',' ', /* product (16) */
    '0','0','0','1'                                       /* revision (4) */
};

static void msc_handle_cbw(void)
{
    const uint8_t *c = msc_outbuf;
    if (msc_outlen < 31u) { ep1_arm_out(); return; }
    uint32_t sig = c[0] | (c[1]<<8) | (c[2]<<16) | ((uint32_t)c[3]<<24);
    if (sig != MSC_CBW_SIG) { ep1_arm_out(); return; }   /* CBW invalide : ignore (jalon) */

    msc_n_cbw++;
    msc_tag  = c[4] | (c[5]<<8) | (c[6]<<16) | ((uint32_t)c[7]<<24);
    msc_dlen = c[8] | (c[9]<<8) | (c[10]<<16) | ((uint32_t)c[11]<<24);
    const uint8_t *cb = &c[15];                           /* bloc de commande SCSI */
    uint8_t op = cb[0];
    msc_last_op = op;
    msc_status = 0;
    msc_residue = msc_dlen;

    switch (op) {
    case 0x00:                                            /* TEST UNIT READY */
        if (!sd_is_ready()) { msc_status=1; msc_set_sense(0x02,0x3A,0x00); }
        msc_residue = 0;
        break;
    case 0x12: {                                          /* INQUIRY */
        uint32_t n = msc_dlen < 36u ? msc_dlen : 36u;
        ep1_tx_data(msc_inquiry, n); msc_residue = msc_dlen - n;
        break;
    }
    case 0x03: {                                          /* REQUEST SENSE */
        uint8_t s[18] = {0x70,0,0,0,0,0,0,10, 0,0,0,0,0,0,0,0,0,0};
        s[2]=msc_skey; s[12]=msc_asc; s[13]=msc_ascq;
        uint32_t n = msc_dlen < 18u ? msc_dlen : 18u;
        ep1_tx_data(s, n); msc_residue = msc_dlen - n;
        msc_set_sense(0,0,0);
        break;
    }
    case 0x1A: {                                          /* MODE SENSE(6) */
        uint8_t wp = msc_writable ? 0x00 : 0x80;          /* byte2 bit7 = write-protect */
        uint8_t m[4] = {3, 0, wp, 0};
        uint32_t n = msc_dlen < 4u ? msc_dlen : 4u;
        ep1_tx_data(m, n); msc_residue = msc_dlen - n;
        break;
    }
    case 0x25: {                                          /* READ CAPACITY(10) */
        uint32_t last = sd_block_count() ? sd_block_count() - 1u : 0u;
        uint8_t cap[8] = { last>>24, last>>16, last>>8, last, 0,0,2,0 }; /* bloc=512 */
        uint32_t n = msc_dlen < 8u ? msc_dlen : 8u;
        ep1_tx_data(cap, n); msc_residue = msc_dlen - n;
        break;
    }
    case 0x28: {                                          /* READ(10) */
        uint32_t lba = ((uint32_t)cb[2]<<24)|((uint32_t)cb[3]<<16)|(cb[4]<<8)|cb[5];
        uint32_t nb  = (cb[7]<<8)|cb[8];
        for (uint32_t i = 0; i < nb; i++) {
            if (sd_read_block(lba + i, msc_blk) != SD_OK) {
                msc_last_sd_err = 1; msc_status=1; msc_set_sense(0x03,0x11,0x00); break;
            }
            ep1_tx_data(msc_blk, 512u);
            msc_n_read++;
        }
        if (!msc_status) msc_residue = (msc_dlen > nb*512u) ? msc_dlen - nb*512u : 0u;
        break;
    }
    case 0x2A:                                            /* WRITE(10) */
        if (!msc_writable) {                              /* carte protégée : refus */
            msc_status = 1; msc_set_sense(0x07,0x27,0x00);/* DATA PROTECT */
            break;                                        /* -> CSW fail (pas de phase data) */
        }
        msc_wlba    = ((uint32_t)cb[2]<<24)|((uint32_t)cb[3]<<16)|(cb[4]<<8)|cb[5];
        msc_wblocks = (cb[7]<<8)|cb[8];
        if (msc_wblocks == 0) { msc_residue = 0; break; } /* rien à écrire -> CSW good */
        msc_phase = 1;                                    /* attend les blocs sur EP1 OUT */
        ep1_arm_out();
        return;                                           /* CSW différé (après réception data) */
    case 0x1E:                                            /* PREVENT/ALLOW MEDIUM REMOVAL */
    case 0x1B:                                            /* START STOP UNIT */
    case 0x35:                                            /* SYNCHRONIZE CACHE */
        msc_residue = 0;
        break;
    default:                                              /* commande non supportée */
        msc_status = 1; msc_set_sense(0x05,0x20,0x00);    /* ILLEGAL REQUEST / invalid op */
        break;
    }

    msc_send_csw();
    ep1_arm_out();                                        /* prêt pour le prochain CBW */
}

/* appelé à chaque fin de transfert EP1 OUT (RXFLVL pktsts=3) */
static void msc_on_out_complete(void)
{
    if (msc_phase == 1) {                                 /* un bloc WRITE vient d'arriver */
        if (msc_outlen >= 512u) {
            if (sd_write_block(msc_wlba, msc_outbuf) != SD_OK) {
                msc_last_sd_err = 2; msc_status = 1; msc_set_sense(0x03,0x0C,0x00);
                msc_wblocks = 0;                          /* abandonne le reste */
            } else { msc_wlba++; msc_wblocks--; msc_n_write++; }
        }
        if (msc_wblocks > 0) {
            ep1_arm_out();                                /* bloc suivant */
        } else {
            msc_phase = 0;
            if (!msc_status) msc_residue = 0;
            msc_send_csw();
            ep1_arm_out();                                /* prêt pour le prochain CBW */
        }
    } else {
        msc_handle_cbw();
    }
}

void usb_poll(void)
{
    uint32_t g = OTG_GINTSTS;

    if (g & GINTSTS_USBRST) {
        OTG_DCFG &= ~(0x7Fu << 4);               /* adresse 0 */
        OTG_GRSTCTL = GRSTCTL_TXFFLSH | (0x10u << 6);   /* flush TX all */
        while (OTG_GRSTCTL & GRSTCTL_TXFFLSH) { }
        OTG_GRSTCTL = GRSTCTL_RXFFLSH;
        while (OTG_GRSTCTL & GRSTCTL_RXFFLSH) { }
        set_addr_pending = 0; g_configured = 0; msc_enabled = 0; msc_phase = 0;
        ep0_prepare_setup();                     /* ré-arme la réception SETUP */
        dbg_state |= (1u << 0);
        g_n_usbrst++;
        OTG_GINTSTS = GINTSTS_USBRST;
    }

    if (g & GINTSTS_ENUMDNE) {
        OTG_DIEPCTL(0) = 0;                      /* EP0 IN MPS = 64 (FS) */
        dbg_state |= (1u << 1);
        OTG_GINTSTS = GINTSTS_ENUMDNE;
    }

    if (g & GINTSTS_RXFLVL) {
        uint32_t sts = OTG_GRXSTSP;
        uint32_t epnum  = sts & 0xF;
        uint32_t pktsts = (sts >> 17) & 0xF;
        uint32_t bcnt   = (sts >> 4) & 0x7FF;
        volatile uint32_t *fifo = OTG_FIFO(0);
        g_n_rxflvl++; g_last_grxstsp = sts;
        if (pktsts == 6) {                        /* paquet SETUP reçu (8 o) — EP0 */
            g_n_setup_pkt++;
            uint32_t w0 = *fifo, w1 = *fifo;
            g_setup[0]=w0; g_setup[1]=w0>>8; g_setup[2]=w0>>16; g_setup[3]=w0>>24;
            g_setup[4]=w1; g_setup[5]=w1>>8; g_setup[6]=w1>>16; g_setup[7]=w1>>24;
            g_setup_ready = 1;
        } else if (pktsts == 2) {                 /* données OUT reçues */
            if (epnum == 1 && msc_enabled) {      /* bulk EP1 OUT -> tampon MSC */
                for (uint32_t i = 0; i < bcnt; i += 4) {
                    uint32_t w = *fifo;
                    for (uint32_t b = 0; b < 4u && (i + b) < bcnt; b++)
                        if (msc_outlen < sizeof(msc_outbuf)) msc_outbuf[msc_outlen++] = (uint8_t)(w >> (8 * b));
                }
            } else {                              /* EP0 OUT (status) : on draine */
                for (uint32_t i = 0; i < bcnt; i += 4) (void)*fifo;
            }
        } else if (pktsts == 3) {                 /* OUT transfer complete */
            if (epnum == 1 && msc_enabled) msc_on_out_complete();
        }
        /* pktsts 4 (SETUP complete) : rien à lire */
    }

    if (g & GINTSTS_OEPINT) {
        uint32_t i = OTG_DOEPINT(0);
        OTG_DOEPINT(0) = i;
        g_n_oepint++; g_last_doepint = i;
        if ((i & (1u << 3)) && g_setup_ready) {   /* STUP : transaction SETUP terminée */
            g_setup_ready = 0;
            g_n_stup++;
            handle_setup(g_setup);
        }
        ep0_prepare_setup();                      /* ré-arme la réception du prochain SETUP */
    }

    if (g & GINTSTS_IEPINT) {
        g_n_iepint++;
        uint32_t i = OTG_DIEPINT(0);
        OTG_DIEPINT(0) = i;
        if (i & 1u) {                             /* XFRC : fin d'un paquet IN */
            if (ep0_in_len) ep0_send_chunk();
            else if (set_addr_pending) {
                OTG_DCFG = (OTG_DCFG & ~(0x7Fu << 4)) | ((uint32_t)set_addr_pending << 4);
                set_addr_pending = 0;
                dbg_state |= (1u << 6);
            }
        }
    }
}

/* snapshot : [0]=CID [1]=GINTSTS [2]=DSTS [3]=dbg_state [4]=configured|DCFG */
void usb_snapshot(uint32_t *out5)
{
    out5[0] = OTG_CID;
    out5[1] = OTG_GINTSTS;
    out5[2] = OTG_DSTS;
    out5[3] = dbg_state;
    out5[4] = (g_configured << 31) | (OTG_DCFG & 0x7FF);
}

/* diagnostic détaillé : [0]=nb RXFLVL [1]=dernier GRXSTSP [2]=nb OEPINT
   [3]=dernier DOEPINT0 [4]=nb STUP [5]=dernier SETUP(4 o) [6]=nb USBRST [7]=nb IEPINT */
void usb_debug(uint32_t *out8)
{
    out8[0] = g_n_rxflvl;  out8[1] = g_last_grxstsp;
    out8[2] = g_n_oepint;  out8[3] = g_last_doepint;
    out8[4] = g_n_stup;    out8[5] = g_last_setup;
    out8[6] = g_n_usbrst;  out8[7] = g_n_iepint;
}

/* diag MSC : [0]=nb CBW [1]=dernier opcode SCSI [2]=nb blocs lus [3]=erreur SD [4]=enabled */
void usb_msc_debug(uint32_t *out5)
{
    out5[0] = msc_n_cbw;
    out5[1] = msc_last_op;
    out5[2] = msc_n_read;
    out5[3] = msc_last_sd_err;
    out5[4] = msc_enabled;
}

/* journal d'énumération : [0]=nb paquets SETUP bruts [1]=index courant du ring
   [2..9]=16 entrées (addr<<8|bReq), 2 par mot (basse=plus ancienne de la paire) */
void usb_log(uint32_t *out10)
{
    out10[0] = g_n_setup_pkt;
    out10[1] = g_log_i;
    for (int i = 0; i < 8; i++)
        out10[2 + i] = g_log[2 * i] | ((uint32_t)g_log[2 * i + 1] << 16);
}

/* PB14/PB15 = broches du PHY HS interne -> mode analogique (le PHY les pilote). */
static void gpio_analog(uint32_t base, uint32_t pin)
{
    uint32_t s2 = pin * 2u;
    GPIO_MODER(base) = (GPIO_MODER(base) & ~(3u << s2)) | (3u << s2);
    GPIO_PUPDR(base) &= ~(3u << s2);
}

/* PB14/PB15 en AF12 = transceiver FS de l'OTG_HS (OTG_HS_DM/DP, mode full-speed). */
static void gpio_af12(uint32_t base, uint32_t pin)
{
    uint32_t s2 = pin * 2u;
    GPIO_MODER(base)   = (GPIO_MODER(base)   & ~(3u << s2)) | (2u << s2);
    GPIO_OTYPER(base) &= ~(1u << pin);
    GPIO_OSPEEDR(base) = (GPIO_OSPEEDR(base) & ~(3u << s2)) | (3u << s2);
    GPIO_PUPDR(base)  &= ~(3u << s2);
    uint32_t sh = (pin - 8u) * 4u;
    GPIO_AFRH(base) = (GPIO_AFRH(base) & ~(0xFu << sh)) | (12u << sh);
}

#define RCC_CR_HSEON    (1u << 16)
#define RCC_CR_HSERDY   (1u << 17)

/* USBPHYC : contrôleur du PHY HS interne */
#define USBPHYC          0x40017C00u
#define PHYC_PLL         REG32(USBPHYC + 0x00)
#define PHYC_TUNE        REG32(USBPHYC + 0x0C)
#define PHYC_LDO         REG32(USBPHYC + 0x18)
#define PHYC_PLL_PLLEN   (1u << 0)         /* bits[3:1] = PLLSEL (fréquence HSE) */
#define PHYC_LDO_STATUS  (1u << 1)
#define PHYC_LDO_ENABLE  (1u << 2)         /* quirk ST : écrire 1 "utilise" le LDO */
#define PHYC_TUNE_DEFAULT 0x00000F13u

#define RCC_APB2_OTGPHYCEN   (1u << 31)
#define RCC_AHB1_OTGHSULPIEN (1u << 30)

#define GCCFG_PHYHSEN         (1u << 23)
#define GUSBCFG_ULPI_UTMI_SEL (1u << 4)
#define GUSBCFG_ULPIFSLS      (1u << 17)
#define GUSBCFG_TSDPS         (1u << 22)
#define GUSBCFG_ULPIEVBUSD    (1u << 20)
#define GUSBCFG_ULPIEVBUSI    (1u << 21)

/* ===== Détection VBUS + bascule d'horloge (pour le firmware intégré) ===== */
#define RCC_CFGR_r       REG32(0x40023808u)
#define RCC_PLLSAICFGR_r REG32(0x40023888u)
#define RCC_DCKCFGR2_r   REG32(0x40023890u)
#define FLASH_ACR_r      REG32(0x40023C00u)

/* USB branché ? VBUS (5 V) arrive sur PB13 via un pont : on lit PB13 en entrée
 * pull-down activé (0 si débranché, 1 si VBUS présent). Marche à 16 MHz, sans PHY. */
int usb_vbus_present(void)
{
    RCC_AHB1ENR |= RCC_GPIOB_EN; (void)RCC_AHB1ENR;
    uint32_t s2 = 13u * 2u;
    GPIO_MODER(GPIOB_BASE) &= ~(3u << s2);                       /* PB13 entrée */
    GPIO_PUPDR(GPIOB_BASE) = (GPIO_PUPDR(GPIOB_BASE) & ~(3u << s2)) | (2u << s2); /* pull-down */
    for (volatile uint32_t t = 0; t < 200000u; t++) { }
    int v = (int)((REG32(GPIOB_BASE + 0x10u) >> 13) & 1u);      /* IDR bit13 */
    GPIO_PUPDR(GPIOB_BASE) &= ~(3u << s2);                       /* retire le pull */
    return v;
}

/* Bascule SYSCLK 16 -> 96 MHz (HSE 25 -> PLL), recette validée (clktest), et
 * reprogramme SysTick pour que ost_system_delay_ms reste en ms à 96 MHz. */
void usb_switch_96mhz(void)
{
    RCC_CR |= (1u << 16);                         /* HSEON */
    while (!(RCC_CR & (1u << 17))) { }            /* HSERDY */
    FLASH_ACR_r = 3u;                             /* latence AVANT de monter */
    RCC_PLLCFGR = 25u | (192u << 6) | (0u << 16) | (1u << 22) | (4u << 24);
    RCC_CR |= (1u << 24); while (!(RCC_CR & (1u << 25))) { }   /* PLLON/RDY */
    RCC_PLLSAICFGR_r = (192u << 6) | (1u << 16) | (4u << 24);
    RCC_CR |= (1u << 28); while (!(RCC_CR & (1u << 29))) { }   /* PLLSAION/RDY */
    RCC_CFGR_r = (RCC_CFGR_r & ~((0xFu << 4) | (7u << 10) | (7u << 13)))
               | (4u << 10) | (4u << 13);         /* PPRE1=PPRE2=/2, HPRE=/1 */
    RCC_CFGR_r = (RCC_CFGR_r & ~3u) | 2u;         /* SW = PLL */
    while (((RCC_CFGR_r >> 2) & 3u) != 2u) { }
    RCC_DCKCFGR2_r |= (1u << 27);                 /* ck48 = PLLSAI-P (inoffensif) */
    SYST_RVR = (96000000u / 1000u) - 1u;          /* 1 ms à 96 MHz */
    SYST_CVR = 0;
}

/* active HSE (quartz, référence de la PLL du PHY) ; 1 si HSERDY, 0 si timeout */
int usb_hse_enable(void)
{
    if (RCC_CR & RCC_CR_HSERDY) return 1;
    RCC_CR |= RCC_CR_HSEON;
    for (volatile uint32_t t = 0; t < 2000000u; t++)
        if (RCC_CR & RCC_CR_HSERDY) return 1;
    return 0;
}

/* horloges : GPIOB (PB14/15 analog), OTG_HS + ULPI + contrôleur PHY HS */
void usb_gpio_clock(void)
{
    RCC_AHB1ENR |= RCC_GPIOB_EN; (void)RCC_AHB1ENR;
    gpio_analog(GPIOB_BASE, 14);
    gpio_analog(GPIOB_BASE, 15);
    RCC_AHB1ENR |= RCC_AHB1ENR_OTGHSEN | RCC_AHB1_OTGHSULPIEN; (void)RCC_AHB1ENR;
    RCC_APB2ENR |= RCC_APB2_OTGPHYCEN; (void)RCC_APB2ENR;
}

static int g_ldo_set = 1;   /* 1 = écrire bit2 (quirk "ENABLE") ; 0 = le laisser à 0 */
void usb_set_ldo_mode(int set) { g_ldo_set = set; }

/* USBPHYC : LDO + PLL. sel = index fréquence HSE (bits[3:1]). Renvoie LDO ready. */
int usb_phyc_pll(uint32_t sel)
{
    int ldo_ok = 0;
    if (g_ldo_set) PHYC_LDO |= PHYC_LDO_ENABLE;
    else           PHYC_LDO &= ~PHYC_LDO_ENABLE;
    for (volatile uint32_t t = 0; t < 300000u; t++)
        if (PHYC_LDO & PHYC_LDO_STATUS) { ldo_ok = 1; break; }
    PHYC_PLL = (sel & 0x7u) << 1;                /* PLLSEL, PLLEN=0 */
    PHYC_TUNE |= PHYC_TUNE_DEFAULT;
    PHYC_PLL |= PHYC_PLL_PLLEN;                  /* démarre la PLL du PHY */
    ost_system_delay_ms(2);                      /* stabilisation horloge PHY */
    return ldo_ok;
}

void usb_disconnect(void) { OTG_DCTL |= DCTL_SDIS; }

void usb_reset_diag(void)
{
    dbg_state = 0; g_n_rxflvl = g_last_grxstsp = g_n_oepint = g_last_doepint = 0;
    g_n_stup = g_last_setup = g_n_usbrst = g_n_iepint = 0;
    g_configured = 0; g_setup_ready = 0;
}

/* init cœur OTG_HS avec PHY HS INTERNE en FULL SPEED (DSPD=01, compatible 16 MHz
   HCLK), puis soft-connect. usb_gpio_clock()+usb_hse_enable() d'abord.
   sel = index fréquence HSE pour la PLL du PHY. Renvoie LDO ready. */
int usb_core_connect(uint32_t sel, uint32_t dspd)
{
    OTG_GAHBCFG = 0;                             /* polling */
    OTG_GCCFG = GCCFG_PHYHSEN | GCCFG_VBDEN;     /* PHY HS + détection VBUS (PB13) */
    OTG_GUSBCFG &= ~(GUSBCFG_TSDPS | GUSBCFG_ULPIFSLS | GUSBCFG_PHYSEL
                   | GUSBCFG_ULPIEVBUSD | GUSBCFG_ULPIEVBUSI | GUSBCFG_ULPI_UTMI_SEL);

    int ldo = usb_phyc_pll(sel);                /* LDO + PLL du PHY */

    while (!(OTG_GRSTCTL & GRSTCTL_AHBIDL)) { }
    OTG_GRSTCTL |= GRSTCTL_CSRST;
    while (OTG_GRSTCTL & GRSTCTL_CSRST) { }
    ost_system_delay_ms(1);

    OTG_GCCFG = GCCFG_PHYHSEN | GCCFG_VBDEN;     /* ré-affirme après reset */
    OTG_GUSBCFG |= GUSBCFG_FDMOD;               /* force device */
    OTG_GUSBCFG = (OTG_GUSBCFG & ~(0xFu << 10)) | (9u << 10);  /* TRDT=9 (comme l'origine) */
    ost_system_delay_ms(50);

    OTG_DCFG = (OTG_DCFG & ~0x3u) | (dspd & 0x3u);  /* 0=HS, 1=FS via PHY HS */
    OTG_PCGCCTL = 0;

    /* FIFO taille HIGH SPEED (relevées live sur l'app d'origine) :
       RX=512 w ; EP0 TX start512 depth128 ; EP1 TX start640 depth372 */
    OTG_GRXFSIZ  = 512;
    OTG_DIEPTXF0 = (128u << 16) | 512;
    OTG_DIEPTXF(1) = (372u << 16) | 640;
    OTG_DIEPMSK  = (1u << 0);
    OTG_DOEPMSK  = (1u << 0) | (1u << 3);
    OTG_DAINTMSK = (1u << 0) | (1u << 16);
    OTG_DIEPCTL(0) = 0;
    OTG_DOEPCTL(0) = 0;
    ep0_prepare_setup();

    ost_system_delay_ms(25);
    OTG_DCTL &= ~DCTL_SDIS;                       /* soft-connect */
    return ldo;
}

/* ===== Voie TRANSCEIVER FS de l'OTG_HS (PB14/15 AF12) =====
 * Hypothèse : le connecteur USB est câblé sur le transceiver FS de l'OTG_HS
 * (c'est cette voie qui faisait voir un USBRST). Horloge FS = CK48 (PLLQ).
 * À appeler APRÈS clock48() (qui fournit PLLQ=48 MHz depuis HSE). */
void usb_fs_bringup(void)
{
    RCC_AHB1ENR |= RCC_GPIOB_EN; (void)RCC_AHB1ENR;
    gpio_af12(GPIOB_BASE, 14);
    gpio_af12(GPIOB_BASE, 15);
    RCC_AHB1ENR |= RCC_AHB1ENR_OTGHSEN; (void)RCC_AHB1ENR;
    RCC_DCKCFGR2 &= ~(1u << 27);                 /* CK48MSEL = PLLQ (48 MHz) */

    OTG_GUSBCFG |= GUSBCFG_PHYSEL;               /* transceiver FS série */
    while (!(OTG_GRSTCTL & GRSTCTL_AHBIDL)) { }
    OTG_GRSTCTL |= GRSTCTL_CSRST;
    while (OTG_GRSTCTL & GRSTCTL_CSRST) { }
    ost_system_delay_ms(1);
    OTG_GUSBCFG |= GUSBCFG_FDMOD;
    ost_system_delay_ms(50);
    OTG_GCCFG = GCCFG_PWRDWN | GCCFG_VBDEN;      /* alim transceiver FS + VBUS */
    OTG_PCGCCTL = 0;
    OTG_DCFG = (OTG_DCFG & ~0x3u) | 0x3u;        /* DSPD=11 : FS (PHY dédié) */
    OTG_GAHBCFG = 0;

    OTG_GRXFSIZ  = 256;
    OTG_DIEPTXF0 = (64u << 16) | 256;
    OTG_DIEPTXF(1) = (128u << 16) | 320;
    OTG_DIEPMSK  = (1u << 0);
    OTG_DOEPMSK  = (1u << 0) | (1u << 3);
    OTG_DAINTMSK = (1u << 0) | (1u << 16);
    OTG_DIEPCTL(0) = 0;
    OTG_DOEPCTL(0) = 0;
    ep0_prepare_setup();

    ost_system_delay_ms(25);
    OTG_DCTL &= ~DCTL_SDIS;
}
