#include "ipdata.h"
#include "standby.h" // v1.80.0 SERVER STANDBY

#if defined(CAMD35_SRV) || defined(CS378X_SRV) || defined(CAMD35_CLI) || defined(CS378X_CLI)
#include "aes.h"
#endif

#define MAX_ACCEPT_THREADS 500
#define KEEPALIVE_NEWCAMD	80


/// FLAGS defined in config
#define FLAG_DEFCONFIG   0x001
// FLAG_DISABLE: by user
#define FLAG_DISABLE     0x002
// FLAG_DISABLE: by user
#define FLAG_EXPIRED     0x004
// FLAG_DELETE: by config reader
#define FLAG_DELETE      0x008
// FLAG_DISCONNECT: by config reader, to reconnect
#define FLAG_DISCONNECT  0x010
//
#define FLAG_WORKTHREAD  0x100

// can send request
#define FLAG_CACHE_SENDREQ 0x0100
// can send reply
#define FLAG_CACHE_SENDREP 0x0200



#define IS_DISABLED(x)  ( x & (FLAG_DISABLE|FLAG_DELETE|FLAG_EXPIRED) )
//|FLAG_EXPIRED

#if TARGET == 3
#define MAX_SIDS 1024
#else
#define MAX_SIDS 4096
#endif

//Don't pack structs on ARM processors like RPI. It causes unaligned access exceptions
#define PACK __attribute__ ((__packed__))



struct sid_chid_data {
	uint16_t sid;
	uint16_t chid;
};

struct sid_chid_ecmlen_data {
	uint16_t sid;
	uint16_t chid;
	uint16_t ecmlen;
	uint8_t cw1cycle; // 1 - 2

	uint32_t ecmnb;
	uint32_t ecmok;
};


#define MAX_CSPORTS 200

struct sharelimit_data {
	uint16_t caid;
	uint32_t provid;
	uint8_t uphops; // 0: deny
};

struct ip2country_data {
	struct ip2country_data *next;
	uint32_t ipstart;
	uint32_t ipend;
	char code[70];
};

struct country_image_data {
	char code[3];
	char name[40];
	int len;
	uint8_t data[512];
};

struct chninfo_data
{
	struct chninfo_data *next;
	uint16_t sid;
	uint16_t caid;
	uint32_t prov;
	uint8_t cw1cycle;
	char name[0];
};

struct providers_data
{
	struct providers_data *next;
	uint32_t caprovid;
	char name[0];
};

struct sid_data
{
	struct sid_data *next;
	//uint8_t nodeid[8]; // CCcam nodeid card real owner, each server has many cards(locals+remote) and propably each server has different locals
	uint16_t sid;
	//uint16_t caid;
	uint32_t prov;
	int val;
};


#if TARGET == 3
#define CARD_MAXPROV 16
#else
#define CARD_MAXPROV 32
#endif

struct cs_card_data
{
	struct cs_card_data *next;
	uint32_t shareid;			// This is for CCcam
	uint32_t localid;			// This is for Fake CCcam Cards
#ifdef CCCAM_CLI
	uint8_t uphops;		// Max distance to get cards
	uint8_t dnhops;
	uint8_t nodeid[8]; // CCcam nodeid card real owner
#endif

	struct sid_data *sids[256]; // 0..FF

	// ECM Statistics
	int ecmerrdcw;  // null DCW/failed DCW checksum (diffeent dcw)
	uint32_t ecmerrdcw_time; // ultima vez que ecmerrdcw++ (para decay no health)
	int ecmnb;	// number of ecm's requested
	int ecmok;	// dcw returned to client
	int ecmoktime;

	uint16_t caid;		// Card CAID
	int  nbprov;				// Nb providers
	uint32_t prov[CARD_MAXPROV];		// Card Providers
};


struct host_data
{
	struct host_data *next;
	uint32_t flags;
	char name[256];
	uint32_t ip;
	uint32_t checkiptime;
	uint32_t clip; // client ip
};

/*
ECM total: 0 (average rate: 0/s)
ECM forwards: 0 
ECM cache hits: 0 
ECM denied: 0 
ECM filtered: 0 
ECM failures: 0
EMM total: 0
*/

struct sms_data {
	struct sms_data *next;
	int status; // bit 0 (0:in,1:out) bit 1 (0:unread/1:read)
	uint32_t hash;
	char msg[1024];
	time_t rawtime;
};

#define CACHE_PROG_DEFAULT 0
#define CACHE_PROG_CSP     1
#define CACHE_PROG_MULTICS 2

#define PEER_OFFLINE       0
#define PEER_ONLINE        1


struct PACK cachepeer_data
{
	// Config data
	struct cachepeer_data *next;
#ifdef PEERLIST
	struct cachepeer_data *nextReq; // Request Peers List
	struct cachepeer_data *nextRep; // Reply Peers List
	struct cachepeer_data *fnext;
#endif
	uint32_t flags;
	uint32_t id; // unique id
	uint32_t srvid; // unique id

	struct host_data *host;
	uint16_t port;

	int fblock0onid;
	int csp;
	int autoadd;
	int fwd; // forward cache

	//number of hits for each profile
	struct {
		int csid;
		int hits;
	} csporthit[MAX_CSPORTS];
	// Share Limits
	struct sharelimit_data sharelimits[100];

	//## Runtime Data
	int runtime; // Added At Runtime

	struct sms_data *sms;

	int outsock;
	uint16_t recvport;
	int status;
	int ping; // <=0 : inactive
	uint32_t lastpingnb; // last ping counter (if failed)
	uint32_t lastpingsent; // last ping sent to peer
	uint32_t lastpingrecv; // last ping received from peer after a ping request

	char program[32]; // Program Name
	char version[32]; // Program version
#ifdef NEWCACHE
	int protocol; // Cache Protocol Version (0:CSP Protocol)
	int ismultics;
#endif

	// All Peer Card List
	uint32_t cards[1024];
	int nbcards;
	// Compatible card list with profiles
	uint32_t comcards[1024];
	int nbcomcards;

	int ipoll;
	//Stat
	int sentreq;
	int sentrep;
	//
	uint8_t crc[4];
/*
	int totreq; // total received requests (+errors)
	int totrep; // total received replies (+errors)
	int rep_badheader; // wrong header
	int rep_badfields; // badfields blocked replies
	int rep_failed; // failed replies
	int rep_baddcw;
*/
	int reqnb; // Total Requests
	int repok; // Total Replies
	int hitnb; // All DCW transferred to clients
	int ihitnb; // Instant Hits

	//int hitfwd;  // Hits forwarded to peer

	//Last Used Cached data
	uint16_t lastcaid;
	uint32_t lastprov;
	uint16_t lastsid;
	uint32_t lastdecodetime;

};

///////////////////////////////////////////////////////////////////////////////

typedef enum
{
	STAT_DCW_SENT,	// no ecm found / DCW was sent to client
	STAT_ECM_SENT,	// ECM was sent to server
	STAT_ECM,		// ECM is waiting to be send
	STAT_DCW		// DCW is waiting to be send
} sendstatus_type;

// CLIENT FLAGS

struct client_info_data
{
	struct client_info_data *next;
	char name[32];
	char value[256];
};

struct PACK cs_client_data
{
	struct cs_client_data *next;
	uint32_t flags;
	uint32_t id; // unique id
	uint32_t pid; // Profile id
	struct cardserver_data *cs;
	uint32_t gid;
	// User/Pass
	char user[64];
	char pass[64];
	uint32_t userhash;
	//
	uint8_t type; // Clients type: NEWCAMD
	// Card
	struct cs_card_data card;
	// v1.70.24: filtro CAID/SID por cliente (anti-swap: nao responder ao CA system errado)
	uint16_t fltonly[8]; uint8_t nfltonly; // whitelist de CAIDs (0 = sem filtro)
	uint32_t fltign[16]; uint8_t nfltign;  // blacklist: (caid<<16)|sid, sid=0 = CAID inteiro
	// Client Info Data
	struct client_info_data *info;
	char *realname;
#ifdef EXPIREDATE
	struct tm enddate;
#endif
	struct host_data *host;
#ifdef CHECK_NEXTDCW
	int dcwcheck;
#endif
	// v1.61.2 FAIR-SHARE: tecto de validacoes do arbitro (validacoes/min, 0=ilimitado)
	uint16_t arbiter_max;

	//## Runtime Data (DYNAMIC)
	uint32_t ip;
	int handle;
	int ipoll;
	uint32_t chkrecvtime; // message recv time
	//
	uint16_t progid; // program id ex: 0x4343=>CCcam/ 0x0000=>Generic
	// Connection time
	struct {
		int status; // 0: not connected / -1: Connecting... / 1: Connected
		uint32_t time; // Last connection time
		uint32_t lastseen; // Last connected time
		uint32_t uptime;
	} connection;

	// Session Key
	uint8_t sessionkey[16];
	struct message_data msg;
	// ECM Stat
	int ecmnb;	// ecm number requested by client
	int ecmdenied;	// ecm number requested by client
	int ecmok;	// dcw returned to client
	int ecmoktime;
	uint32_t lastactivity; // Last Received Packet
	uint32_t lastecmtime; // Last ecm time, if it was more than 5mn so reconnect to client
	uint32_t lastdcwtime; // last good dcw time sent to client

#ifdef SRV_CSCACHE
	int cachedcw; // dcw from client
#endif

	int freeze; //a freeze: is a decode failed to a channel opened last time within 3mn
	int zap;
	int nblogin; // Total Number of logins
	int nbloginerror; // Total Number of logins
	int nbdiffip; // Total Number of logins with different IP's

	// ECM
	struct {
		int busy; // if ecmbusy dont process anyother ecm until that current ecm was finished
		sendstatus_type status; // answer was sent to client?
		// Ecm Data
		uint32_t recvtime; // ECM Receive Time in ms
		ECM_DATA *request;
		uint32_t hash; // to check for ecm
		int climsgid; // MessageID for the ecm request
	} ecm;

	//Last Used Share Saved data
	struct {
		ECM_DATA *request;
		uint16_t caid;
		uint32_t prov;
		uint16_t sid;
		uint32_t hash;
		uint8_t tag;
		int status;
		uint8_t dcw[16];
		int dcwsrctype;
		int dcwsrcid;
		uint32_t cardid;
		uint32_t decodetime;
	} lastecm; // Last decoded ecm

};


// cs : newcamd
// cc : cccam

struct cardserver_data
{
	struct cardserver_data *next;
	uint32_t flags;

	uint32_t id; // unique id
	char name[64];
	//NEWCAMD SERVER
	struct {
		struct cs_client_data *client;
		int totalclients;
		uint32_t flags;
		uint8_t key[16];
		int port; // output port
		SOCKET handle;
		int ipoll;
		// for faster poll()
		struct {
			struct pollfd pfd[NEWCAMD_MAX_PFD];
			int count;
			int update;
			int ipoll;
		} clipfd;
	} newcamd;

	struct ecm_request *ecmdata;
	int totalecm;

	//CARD
	struct {
		uint16_t caid;		// Card CAID
		int  nbprov;				// Nb providers
		struct {
			uint32_t id;
			// SIDS
			struct {
				int deny;
				int total;
				struct sid_chid_ecmlen_data *data;
			} sidlist;
		} prov[CARD_MAXPROV];		// Card Providers
	} card;

	// SIDS
	struct {
		int deny;
		int total;
		struct sid_chid_ecmlen_data *data;
	} sidlist;

	//OPTIONS
	struct {
		uint16_t onid;

		struct {
			uint32_t timeout; // decode timeout in ms
#ifdef CHECK_NEXTDCW
			uint8_t check;
			uint8_t halfnulled;
#ifdef DCWSWAP
			uint8_t swap;
#endif
#endif
			int retry; // number of retries to decode ecm
			uint8_t silentnok; // SILENT NOK: adiar a resposta NOK ao cliente (box espera sem reconectar)
			uint8_t cak7;      // DCW CAK7: transformacao CAK7 Merlin da CW (NDS/Nagra 09xx/1802/1814)
			uint8_t cak7inv;   // v1.48 DCW CAK7 INVERSE: usa a permutacao inversa (fonte entrega icam)
			uint8_t dcwlog;    // DCW LOG: regista as CWs em hex no debug (aprendizagem CAK7)
			uint8_t lastcwon_nok; // DCW LASTCWONNOK: em NOK reenvia a ultima CW valida do canal
			uint8_t cycleengine; // v1.40 DCW CYCLE ENGINE: motor unico de ciclo (aprende cadencia + alternancia)
			uint32_t badcwttl;  // v1.40 DCW BADCW TTL: minutos que um reader e saltado num canal com CW ma (0=10)
		int badcwrecon; // v1.44 DCW BADCW RECONNECT: cwbad efectivas que forcam reconexao do reader (0=off)
			uint8_t deadchan;       // v1.48 DEADCHAN: suprime o storm em canais sem resposta (def ON)
			uint32_t deadchan_mintime; // v1.48 DEADCHAN MINTIME: minutos sem resposta para marcar (def 5)
			uint32_t deadchan_retry;   // v1.48 DEADCHAN RETRY: segundos entre probes de recuperacao (def 60)
			uint32_t pacing;       // v1.48 DCW PACING: intervalo minimo (ms) entre pedidos do mesmo canal ao mesmo reader (0=off)
			uint8_t rawlog;        // v1.48 DCW RAWLOG: captura a CW crua (pre-transformacao) + classifica raw/wrapped
			uint8_t halfrotate;    // v1.55 DCW HALFROTATE: filtro de rotacao CW0/CW1 (rejeita fakes de periodo)
			uint8_t halfrepeat_ttl; // v1.55 DCW HALFREPEAT TTL: janela de repeticoes de meia-CW (2..8, def 3)
			uint8_t arbiter;       // v1.55 DCW ARBITER: validar a CW contra o reader marcado arbiter=yes
			uint8_t arbiter_serve; // v1.55 DCW ARBITER SERVE: em discordancia entregar a CW do arbitro
			uint32_t arbiter_rate; // v1.55 DCW ARBITER RATE: % dos ECMs validados (0=off, 100=todos)
			uint8_t agree;         // v1.55.1 DCW AGREE: N fontes com a MESMA CW p/ aceitar (0/1=off)
			uint16_t arbiter_defmax; // v1.61.2 DCW ARBITER MAX: cap de validacoes/min por cliente (0=off)
			uint8_t probe;           // v1.71 DCW PROBE: 0=off 1=LOG (so regista) 2=ENFORCE (exclui reader que responde a ECM lixo)
			uint32_t probe_interval; // v1.71 DCW PROBE INTERVAL: segundos entre rondas de sondas por reader (def 300)
		} dcw;

#define SILENT_NOK_DELAY 2500 // ms: NOK adiado e enviado antes do timeout da box

		uint8_t checkecm; // viaccess ecm
		uint8_t checkecmlength; // length header

		int maxfailedecm; // Max failed ecm per sid

		int faccept0sid;
		int faccept0provider;
		int faccept0caid;
		// share into servers
		int fsharecccam;
		int fsharenewcamd;
		int fsharemgcamd;

		// allow incoming dcw from...
		int fallowcccam;	// Allow cccam server protocol to decode ecm
		int fallownewcamd;	// Allow newcamd server protocol to decode ecm
		int fallowskipcwc;	// Skip Same CW (protecao cws fakes repetidas)
		// v1.40 SERVERS: lista explicita de readers que este perfil pode usar
		// (0 entradas = comportamento classico: todos os readers que batem no CAID/PROV/SID)
		#define MAX_PROFILE_SERVERS 32
		uint16_t servers[MAX_PROFILE_SERVERS];
		int nbservers;
		// NAGRA protection (caid 18xx/19xx): checksum + provider
		// (o ciclo passou para o CYCLE ENGINE v1.40)
		struct {
			int enable;     // ENABLE NAGRA
			int chk;        // NAGRA CHK (checksum das 4 quads)
			int prov;       // NAGRA PROV (provider na lista do perfil)
			int onbad;      // NAGRA ONBAD (1=drop, 0=so log)
		} nagra;
		// SKIPCWC exclusions por SID (por perfil)
		struct {
			int active;             // DCW SKIPCWC_EXCLUDE_SIDS_ACTIVE
			uint16_t sids[64];      // DCW SKIPCWC_EXCLUDE_SIDLIST
			int nsids;
		} skipcwc_exclude;
		// ECM FILTER: regras genericas de validacao do ECM (PREFIX/LEN/BYTE INMASK)
		struct {
			int enable;
			int mode;    // 0=LOGONLY 1=DROP
			int nrules;
			struct {
				uint8_t type;    // 1=PREFIX 2=LEN 3=BYTE
				uint8_t off;     // BYTE: posicao no ECM (a partir de 0)
				uint64_t mask;   // BYTE: bitmask (bit do valor do byte tem de estar ativo)
				uint8_t nvals;
				uint32_t vals[16]; // PREFIX: (nbytes<<24)|b0<<16|b1<<8|b2 ; LEN: comprimento
			} rules[16];
		} ecmfilter;
		// ECMRATELIMIT: protecao do cartao fisico
		struct {
			int sidtime;  // ms entre ECMs do mesmo SID (0=off)
			int maxecm;   // max ECMs por segundo no perfil (0=off)
		} ratelimit;
		int fenablelite;   // ENABLE LITE (filtro de canais CCcam.lite, default OFF)
		// Health scoring (ordena/elimina servers por saude: sucesso, latencia,
		// estabilidade, erros) - pesos configuraveis por perfil
		struct {
			int enable;     // HEALTH ENABLE
			int wsuc;       // HEALTH WEIGHTS: peso do sucesso (%)
			int wlat;       // peso da latencia (%)
			int wsta;       // peso da estabilidade (%)
			int werr;       // peso da penalizacao de erros (%)
			int minecms;    // HEALTH MINECMS (amostras minimas antes de pontuar)
			int dropoff;    // HEALTH DROPOFF (score minimo para participar, 0=off)
		} health;
		// Fallback cross-protocol: ordem de preferencia de protocolos
		// por perfil. So os protocolos na lista participam; o timeout
		// adia os fallbacks enquanto existirem servers do protocolo
		// preferido disponiveis.
		struct {
			int enable;         // FALLBACK ENABLE
			uint8_t order[8];   // FALLBACK ORDER: tipos por ordem (0=end)
			int timeout;        // FALLBACK TIMEOUT (ms)
		} fallback;
		int fallowcache;
#ifdef CACHEEX
		int fallowcacheex;
		uint32_t cacheexvalidtime;
		struct {
			int maxhop;
		} cacheex;
#endif

		int cachetimeout;
		int cachesendreq;
		int cacheresendreq;
		int cachesendrep;

		int fmaxuphops; // allowed cards distance to decode ecm
		// Servers Config
		struct {
			uint32_t max;		// Maximum sevrer nb available to decode one ecm request
			uint32_t first; // on start request servers number
			uint32_t ask;    // v1.55.1 SERVER ASK: quantos servers perguntar em paralelo por ECM (0=classico 1)
			uint32_t interval;    // interval between 2 same ecm request to diffrent server
			uint32_t timeout;     // timeout for resending ecm request to server
			uint32_t timeperecm;  // min time to senddo a request
			uint32_t validecmtime;  // max server ecm reply time
			uint32_t threshold; // Threshold of cs number to decode ecm
			int standby;        // v1.80.0 SERVER STANDBY: segundos em standby depois de um ECM sem resposta (0 = desligar, classico)
			int standbyretry;   // v1.80.0 SERVER STANDBY RETRY: minutos de pausa do canal nesse reader (dobra a cada falha; 0 = sem pausa)
			int standbymax;     // v1.80.0 SERVER STANDBY MAXFAILS: timeouts seguidos sem resposta que obrigam a religar (0 = nunca)
			uint32_t fastest;   // v1.70.25 SERVER FASTEST: escalao (ms) p/ ordenar fontes por velocidade (0=off, round-robin classico)
		} server;
		// Server Retry
		struct {
			int newcamd; // Newcamd Retries
			int cccam; // CCcam Retries
		} retry;
	} option;

	int ecmlen[30];

	// ECMRATELIMIT state (por perfil)
	uint32_t rl_win_time;  // janela de 1s para o contador MAXECM
	int rl_win_count;
	struct { uint16_t sid; uint32_t time; } rl_sid[8];
	int rl_sid_idx;

	///////////////////////////////////////////////////////////////////////////

	struct {
		uint32_t csp;
#ifdef CACHEEX
		uint32_t cacheex;
#endif
		struct {
			uint32_t csp;
#ifdef CACHEEX
			uint32_t cacheex;
#endif
		} instant;
	} hits;

	///////////////////////////////////////////////////////////////////////////

	// ECM Stat
	int ecmaccepted;	// accepted ecm
	int ecmdenied;	// denied/filtred ecm
	int ecmok;	// good dcw
	int ecmoktime;

	int ttime[101]; // contains number of dcw/time (0.0s,0.1s,0.2s ... 2.9s)
	int ttimecache[101]; // for cache only
	int ttimecacheex[101]; // for cacheEX only
	int ttimecards[101]; // for cards only
#ifdef SRV_CSCACHE
	int ttimeclients[101]; // for cards only
#endif
	// Last Decode
	struct {
		void *ecm;
		uint32_t ecmtime; // Last ecm time, if it was more than 5mn so reconnect to client
		uint32_t dcwtime; // last good dcw time sent to client
	} last;

	struct {
		uint16_t sid;
		uint16_t nbsrv;
	} deniedsids[1024]; // Runtime deniedsids

	int ecmbusysrv; // nb of ecm returned with busy srv

};



///////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////

//server is in config
#define FLAGSRV_CONFIG  1

// Server/client type
#define TYPE_NEWCAMD    1
#define TYPE_CCCAM      2
#define TYPE_GBOX       3
#define TYPE_CAMD35     5
#define TYPE_CS378X     6
#define TYPE_MGCAMD     8
#define TYPE_CACHE      9



struct PACK server_data
{
	struct server_data *next;
	uint32_t flags;
	uint32_t id; // unique id
	//*** Config DATA
	uint8_t type; // Clients type: NEWCAMD/CCcam
	struct host_data *host;
	int port;
	char user[64];
	char pass[64];
	char name[64]; // nome do reader (opcao { name="..." })
#ifdef CACHEEX
	int cacheex_mode; // only for CCcam Server
	int cacheex_maxhop;
	int cacheex_forward;
	//number of hits for each profile
	struct {
		int csid;
		int hits;
	} csporthit[MAX_CSPORTS];
#endif

	pthread_mutex_t lock;
	pid_t pid;
	pthread_t tid;

	// Newcamd
	uint8_t key[16];
	// Profiles
	uint16_t csport[MAX_CSPORTS];
	// Server Priority
	int priority; // Priority Server
	// v1.40: hop da fonte (1 = directa/limpa, N = circuito multi-hop). 0 = desconhecido.
	uint8_t hop;
	// Nao aplicar a protecao anti-loop (cliente e reader no mesmo IP externo)
	uint8_t nocheck;
	struct srv_standby_data sb; // v1.80.0 SERVER STANDBY: reader sem resposta fica em standby em vez de ser desligado
	// v1.70.18: nao rejeitar CWs deste reader por checksum invalido (so' null/bad/fake continuam rejeitadas)
	uint8_t nochecksum;
	// v1.48: reescrever o provid para 0 nos pedidos a este reader
	uint8_t providrewrite;
	// v1.48.2: reader stealth (server nao anuncia cards) - enviar ECMs na mesma
	uint8_t stealth;
	// v1.55: reader arbiter (fonte de confianca) - fora da rotacao normal,
	// so e perguntado para VALIDAR CWs (ver DCW ARBITER no perfil)
	uint8_t arbiter;
	// v1.62 TRUTH: classificacao raw/wrap das CWs desta fonte (CWPK/grace)
	uint32_t cws_raw;
	uint32_t cws_wrap;
	// v1.63 SHEEP DETECTOR: divergencia de CW vs a maioria das fontes
	// (a fonte que diverge de forma consistente e a candidata a "ovelha
	// limpa" - a unica com a rotacao verdadeira num saco marcado)
	uint32_t sheep_served;   // CWs comparaveis (outras fontes na janela)
	uint32_t sheep_diverged; // CWs que divergiram da maioria recente
	uint32_t sheep_div_time; // ultima divergencia (para decay)
	// NOK cache: ultimos NOK por canal (evita martelar o reader em zappings)
	#define NOK_CACHE_MAX 32
	uint32_t nok_time[NOK_CACHE_MAX]; // GetTickCount do NOK
	uint16_t nok_caid[NOK_CACHE_MAX];
	uint16_t nok_sid[NOK_CACHE_MAX];
	int nok_idx;
	// BAD CW cache (v1.40): canais onde este reader entregou CW ma (lixo/checksum/stale)
	// - salta o reader so nesse canal durante o TTL (o reader continua a servir o resto)
	#define BADCW_CACHE_MAX 64
	uint32_t bad_time[BADCW_CACHE_MAX];
	uint16_t bad_caid[BADCW_CACHE_MAX];
	uint16_t bad_sid[BADCW_CACHE_MAX];
	int bad_idx;
	uint32_t badchannels; // nr de canais distintos flaggados (para quarentena global)
	uint32_t badcw_lastrecon; // v1.44: ultima reconexao forcada por cwbad (cooldown 15min)
	// PACING (v1.48): ultima vez que este reader foi pedido por canal
	#define PACE_CACHE_MAX 32
	uint32_t pace_time[PACE_CACHE_MAX];
	uint16_t pace_caid[PACE_CACHE_MAX];
	uint16_t pace_sid[PACE_CACHE_MAX];
	int pace_idx;
	// BUDGET ENGINE (v1.49): orcamento da fonte (cws/min) - anti-sujar o cartao
	#define BUDGET_GROUP_MAX 8
	uint16_t budget_max;    // BUDGET MAX: teto manual em cws/min (0 = sem teto)
	uint16_t budget_ask;    // v1.50 BUDGET ASK: teto de pedidos/segundo (0 = sem teto)
	uint8_t  budget_group;  // BUDGET GROUP: id do orcamento partilhado (0 = so este reader)
	uint8_t  budget_on;     // 1 = motor activo para este reader
	uint8_t  guigroup;      // v1.51: grupo de apresentacao na GUI (0 = usar o type)
	// Share Limits
	struct sharelimit_data sharelimits[100];
	// ACCEPTED SIDs
	struct sid_chid_data *sids; // Accepted sids

	//*** DYNAMIC DATA
	char *progname; // Known names
	char version[32];
	uint8_t sessionkey[16];
	struct message_data msg;
#ifdef CLI_CSCACHE
	int cscached; // flag for newcamd cached servers
#endif
	int error;
	char *statmsg; // Connection Status Message
	//CCcam additional data
#ifdef CCCAM_CLI
	struct cc_crypt_block sendblock;	// crypto state block
	struct cc_crypt_block recvblock;	// crypto state block
	uint8_t nodeid[8];
	char build[32];
#endif

#if defined(CAMD35_CLI) || defined(CS378X_CLI)
	// AES KEYS (camd35/cs378x cacheex)
	AES_KEY decryptkey;
	AES_KEY encryptkey;
	uint32_t ucrc;
#endif

	//Connection Data
	SOCKET handle;
	int ipoll;
	uint32_t chkrecvtime; // message recv time
	struct cs_card_data *card;

	// Connection data
	struct {
		int status; // 0: not connected / -1: Connecting... / 1: Connected
		uint32_t time; // Last re/connection time
		uint32_t lastseen; // Last connected time
		uint32_t uptime;
		uint32_t delay; // delay for next reconnect
	} connection;

	// TCP Connection Keepalive
	uint32_t ping; // ping time;
	struct {
		uint32_t status; // CON: Keepalive packet was sent to server and we have no response. / DIS: Retry number of reconnection
		uint32_t time;   // CON: last Keepalive sent time / DIS: start time for trying connection
	} keepalive;

	// ECM Statistics
	int ecmtimeout; // number of errors for timeout (no cw returned by server)
	int ecmerrdcw;  // null DCW/failed DCW checksum (diffeent dcw)
	uint32_t ecmerrdcw_time; // ultima vez que ecmerrdcw++ (para decay no health)
	uint32_t cwbad;  // v1.30.1: CWs inteligentes flaggadas (nagra/cwlr/cwpk) - lixo de cartao marcado
	uint32_t cwbad_time; // ultima vez que cwbad++ (para decay no health)
	uint32_t divcount; // v1.48: CWs divergentes da aceite neste reader
	uint16_t div_caid; // v1.48: ultimo canal com divergencia
	uint16_t div_sid;
	uint32_t div_time;
	int ecmnb;	// total number of ecm requests
	int ecmok;	// dcw returned to client
	int ecmoktime;
	int ecmperhr;
	int hits;

	// v1.71 DCW PROBE: sondas de integridade por reader newcamd (ECM lixo / ECM repetida).
	// Um card real nao responde a uma ECM lixo e devolve sempre a mesma CW para a mesma ECM.
	ECM_DATA *probe_ecm;      // ECM sintetica da sonda (malloc na 1a sonda)
	uint8_t probe_active;     // 0=nenhuma em voo, 1=lixo em voo, 2=repeticao em voo
	uint8_t probe_stage;      // 0=proxima sonda e' lixo, 1=proxima e' repeticao
	uint8_t probe_fake;       // a ultima sonda lixo recebeu CW (o reader nao decifra)
	uint8_t probe_ghave;      // probe_gcw valido (resposta CW a ECM lixo na ronda probe_round)
	uint16_t probe_fake_caid; // caid onde foi detetado
	uint32_t probe_time;      // tick do envio da sonda em voo
	uint32_t probe_next;      // tick da proxima sonda
	uint32_t probe_round;     // ronda da ultima sonda lixo (todos os readers da ronda usam o mesmo lixo)
	uint32_t probe_group;     // readers com a mesma CW para o mesmo lixo = mesmo backend (id do grupo)
	uint8_t probe_gcw[16];
	uint32_t probe_garb_ans, probe_garb_nok; // sonda lixo: respondeu CW / nao respondeu CW
	uint32_t probe_rep_same, probe_rep_diff, probe_rep_nok; // sonda repeticao: igual / diferente / sem CW
	struct {
		uint16_t caid; uint16_t sid; uint32_t provid; int len;
		uint8_t ecm[MAX_ECM_SIZE]; uint8_t cw[16]; uint32_t time;
	} probe_keep; // ultima ECM real respondida (para a sonda de repeticao)

	// v1.43: historico 24h para a CW Monitoring (amostra 15min, anel 96)
	#define HIST_MAX 96
	uint32_t hist_nb[HIST_MAX];    // ECMs pedidos na janela de 15min
	uint32_t hist_ok[HIST_MAX];    // entregues com sucesso
	uint32_t hist_cwbad[HIST_MAX]; // cwbad (lixo) na janela
	uint8_t  hist_idx;             // proxima posicao do anel
	int hist_prevnb, hist_prevok;
	uint32_t hist_prevcwbad;

#ifdef CACHEEX
	struct {
		uint32_t push[10]; // Requests
		uint32_t got[10]; // byhop
		uint32_t badcw;
		uint32_t csp; // Replies from csp cache
		uint32_t hits; // ecm hits
		uint32_t ihits; // instant hits
		uint16_t lastcaid;
		uint32_t lastprov;
		uint16_t lastsid;
		uint32_t lastdecodetime;
	} cacheex;
#endif

	// CURRENT ECM DATA
	int busy; // cardserver is busy (ecm was sent) / or not (no ecm sent/dcw returned)
	struct cs_card_data *busycard; // card
	uint32_t busycardid; // card
	struct {
		ECM_DATA *request;
		int id; // ecm id
		uint32_t hash; // to check for ecm
		uint32_t msgid;
	} ecm;

	// Last ECM Stat
	uint32_t lastecmoktime;
	uint32_t lastecmtime; // Last ecm time, if it was more than 5mn so reconnect to client
	uint32_t lastdcwtime; // last good dcw time sent to client

	int retry; // nb of retries of the current ecm request

	struct {
		int csid;
		int ecmnb;
		int ecmok;
		uint32_t ecmoktime;
		int hits; // Ecm hits got from this server 
	} cstat[MAX_CSPORTS];
};

// NOK cache por reader+canal (loadbalance.c) - prototipos partilhados
// (loadbalance.c e incluido via th-ecm.c; cli-*.c chamam estas funcoes)
void srv_nok_record(struct server_data *srv, uint16_t caid, uint16_t sid);
// v1.62 DASHBOARD: contadores globais dos novos widgets (definidos em th-ecm.c)
extern uint32_t g_arbiter_asks;
extern uint32_t g_arbiter_match;
extern uint32_t g_arbiter_discorda;
extern uint32_t g_arbiter_discard;
extern uint32_t g_hrot_rej;
extern uint32_t g_agree_rej;

// v1.71 DCW PROBE (definido em probe.c)
#define PROBE_TIMEOUT 6000   // ms: sem resposta da sonda -> libertar o reader (sem desligar)
#define PROBE_REPLAY_MIN 45000 // ms: idade minima da ECM repetida
void probe_after_good(struct server_data *srv, ECM_DATA *ecm, uint8_t *cw);
void probe_reply(struct server_data *srv, ECM_DATA *ecm, uint8_t *cw);
void probe_timeout(struct server_data *srv);
void probe_retest(struct server_data *srv, struct cardserver_data *cs, ECM_DATA *ecm);
extern uint32_t g_verdict_ok;
extern uint32_t g_verdict_black;
int arbiter_fairshare_dump(char *buf, int bufsz); // v1.62 dashboard
void srv_pace_record(struct server_data *srv, uint16_t caid, uint16_t sid); // v1.48 pacing
int srv_pace_check(struct server_data *srv, uint16_t caid, uint16_t sid, uint32_t ms); // v1.48 pacing
void srv_budget_add(struct server_data *srv); // v1.49: CW servida pela fonte (consumo)
int srv_budget_pressure(struct server_data *srv); // v1.49: 0-100 (% do teto usado)
int srv_budget_full(struct server_data *srv); // v1.49: 1 = fonte no teto (nao pedir)
void srv_budget_values(struct server_data *srv, uint32_t *cons, uint32_t *ceiling, int *pct); // v1.51: valores separados
int srv_budget_ask_check(struct server_data *srv); // v1.50: 1 = pode pedir (teto de asks/s)
void srv_budget_ask_add(struct server_data *srv); // v1.50: conta 1 ask enviado
int srv_nok_check(struct server_data *srv, uint16_t caid, uint16_t sid);
uint32_t dcwchan_getcadence(uint16_t caid, uint32_t provid, uint16_t sid);
int dcwchan_stale_hold(uint16_t caid, uint32_t provid, uint16_t sid); // v1.44 gate do stale-hold
int dcwchan_engine(ECM_DATA *ecm, uint8_t dcw[16]); // v1.46: validacao/aprendizagem dos pushes cacheex
int dcwchan_badident_check(uint16_t caid, uint32_t provid); // v1.46 B8: ident mau (aprendido)
void deadchan_answer(uint16_t caid, uint32_t provid, uint16_t sid); // v1.48: canal respondeu
int deadchan_suppress(uint16_t caid, uint32_t provid, uint16_t sid, struct cardserver_data *cs); // v1.48: storm off
int deadchan_top(int max, uint16_t *caid, uint32_t *provid, uint16_t *sid, uint32_t *age); // v1.48: para a GUI
int nanoch_top(int max, uint16_t *caid, uint32_t *provid, uint16_t *sid, uint8_t *nn, uint8_t *n1, uint8_t *n2); // v1.48
void verdict_serve(uint16_t caid, uint32_t provid, uint16_t sid, uint8_t *cw, int srctype, int srcid); // v1.48
int verdict_report(uint16_t caid, uint32_t provid, uint16_t sid, uint8_t *cw, int ok); // v1.48
void sheep_serve(uint16_t caid, uint32_t provid, uint16_t sid, uint8_t *cw, int srctype, int srcid); // v1.63 ovelha
void cwpk_test_key(uint8_t *key16, char *out, int outlen); // v1.48 CWPKTEST telnet
void dcw_badmark(int srcid, uint16_t caid, uint16_t sid);
int cfg_default_badcwrecon(void); // v1.44 DCW BADCW RECONNECT do DEFAULT section

// v1.45: camd35/cs378x cacheex (msg-camd35.c)
#include "aes.h" // fix CI build-musl: AES_KEY usado abaixo (config.c standalone)
void camd35_init_data( char *user, char *pass, AES_KEY *encryptkey, AES_KEY *decryptkey, uint32_t *ucrc);

// v1.41 pagina Vigia (GUI): estado do cycle engine por canal
struct dcwchan_info {
	uint16_t caid;
	uint32_t provid;
	uint16_t sid;
	uint32_t cadence;   // ms aprendidos (0 = ainda nao aprendeu)
	uint8_t samples;
	uint32_t anomalies;
};
int dcwchan_stats(struct dcwchan_info *out, int max); // devolve o nr de entradas
// filtro de satelites: CAID com perfil no projeto? (main.c)
int caid_in_profiles(uint16_t caid);

// v1.70.27 CHANHEALTH: saude por canal (caid:sid) + auto-deteccao de porta envenenada (chanhealth.c)
#define CHANHEALTH_MAX 1024
struct chanhealth_data {
	uint16_t caid;
	uint16_t sid;
	uint32_t cwcount;   // CWs entregues ao cliente
	uint32_t nokcount;  // re-pedidos (feedback do cliente = CW nao serviu)
	uint32_t lat_sum;   // soma de latencias (ms) p/ media
	uint32_t lat_max;
	uint32_t lastseen;  // GetTickCount da ultima actividade
	uint32_t lastlog;   // rate-limit do log CAIDGUARD
};
extern struct chanhealth_data g_chanhealth[CHANHEALTH_MAX];
extern uint8_t g_caidguard; // 0=OFF 1=LOG 2=ENFORCE
void chanhealth_record_cw(uint16_t caid, uint16_t sid, uint32_t lat_ms);
void chanhealth_record_nok(uint16_t caid, uint16_t sid);
int  chanhealth_is_poisoned(uint16_t caid, uint16_t sid);
int  caidguard_blocks(uint16_t caid, uint16_t sid);



#ifdef CCCAM_SRV

struct PACK cc_client_data { // Connected Client
	//### Config Data (STATIC)
	struct cc_client_data *next;
#ifdef ECMLIST
	struct cc_client_data *nextEcm; // In ECM List
#endif
	struct cc_client_data *inext; // fd fast lookup
	uint32_t flags;

	uint32_t id; // unique id
	struct cccam_server_data *parent;
	//fline
	char user[64];
	char pass[64];
	uint32_t userhash;
	uint8_t dnhops;		// Max Down Hops
	uint8_t uphops;		// Max distance to get cards
	uint8_t allowemm;		// Client has rights for au
#ifdef CACHEEX
	int cacheex_mode;
#endif
#ifdef CHECK_NEXTDCW
	int dcwcheck;
#endif

	// v1.61.2 FAIR-SHARE: tecto de validacoes do arbitro (validacoes/min, 0=ilimitado)
	uint16_t arbiter_max;

	// v1.70.24: filtro CAID/SID por cliente (anti-swap: nao responder ao CA system errado)
	uint16_t fltonly[8]; uint8_t nfltonly; // whitelist de CAIDs (0 = sem filtro)
	uint32_t fltign[16]; uint8_t nfltign;  // blacklist: (caid<<16)|sid, sid=0 = CAID inteiro

	struct {
		int checknodeid;
		uint8_t nodeid[8];
		char version[32];
	} option;

	// Profiles
	uint16_t csport[MAX_CSPORTS];
	// Share Limits
	struct sharelimit_data sharelimits[100];
	// Client Info Data
	struct client_info_data *info;
	char *realname;
#ifdef EXPIREDATE
	struct tm enddate;
#endif
	struct host_data *host;

//#ifndef PUBLIC
//	int badcw; // if yes => send badcw to client :D
//	int infraction; /// INFRACTION => FREEZE
//#endif

	//## Runtime Data (DYNAMIC)
	uint32_t ip;
	int handle;				// SOCKET
	int ipoll;
	uint32_t chkrecvtime; // message recv time
	// CCcam Connection Data
	struct cc_crypt_block sendblock;	// crypto state block
	struct cc_crypt_block recvblock;	// crypto state block
	struct message_data msg;
	// Connection time
	struct {
		int status; // 0: not connected / -1: Connecting... / 1: Connected
		uint32_t time; // Last connection time
		uint32_t lastseen; // Last connected time
		uint32_t uptime;
	} connection;
	// Client Info
	uint8_t nodeid[8];
	char version[32];
	char build[32];

	int cardsent; // flag

#ifdef CACHEEX
	//number of hits for each profile
	struct {
		int csid;
		int hits;
	} csporthit[MAX_CSPORTS];
#endif

	// ECM Stat
	int ecmnb;	// ecm number requested by client
	int ecmdenied;	// ecm number requested by client
	int ecmok;	// dcw returned to client
	int ecmoktime;

#ifdef CACHEEX
	struct {
		int push[10]; // Requests
		int got[10]; // Replies
		uint32_t badcw;
		int csp; // Replies from csp cache
		int hits; // ecm hits
		int ihits; // instant hits
		uint16_t lastcaid;
		uint32_t lastprov;
		uint16_t lastsid;
		uint32_t lastdecodetime;
	} cacheex;
	pid_t pid;
	pthread_t tid;
#endif

	// last packets time
	uint32_t lastactivity; // Last Received Packet
	uint32_t lastecmtime; // Last ecm time, if it was more than 5mn so reconnect to client
	uint32_t lastdcwtime; // last good dcw time sent to client

	int freeze; //a freeze: is a decode failed to a channel opened last time within 3mn
	int zap;
	int nblogin; // Total Number of logins
	int nbloginerror; // Total Number of logins
	int nbdiffip; // Total Number of logins with different IP's
	int nbdcwerr; // dcw sent to client but not client never received it !!!

	// Current ecm request data
	struct {
		int busy; // if ecmbusy dont process anyother ecm until that current ecm was finished
		sendstatus_type status; // answer was sent to client?
		uint32_t cardid;
		// Ecm Data
		uint32_t recvtime; // ECM Receive Time in ms
		ECM_DATA *request; //ecmid
		uint32_t hash; // to check for ecm
		char *statmsg; // DCW Status Message
	} ecm; // current ecm to decode

	//Last Used Share Saved data
	struct {
		ECM_DATA *request;
		uint16_t caid;
		uint32_t prov;
		uint16_t sid;
		uint32_t hash;
		uint8_t tag;
		int status;
		uint8_t dcw[16];
		int dcwsrctype;
		int dcwsrcid;
		uint32_t cardid;
		uint32_t decodetime;
	} lastecm; // Last decoded ecm

};

#endif

#ifdef CCCAM

struct cccam_server_data {
#ifdef CCCAM_SRV
	struct cccam_server_data *next;
	uint32_t flags;
	struct cc_client_data *client;
	struct cc_client_data *cacheexclient;
	int totalclients;
	int id;
	int handle;
	int ipoll;
	int port; // output port
	struct ip_hacker_data *iplist;
	// for faster poll()
	struct {
		struct pollfd pfd[CCCAM_MAX_PFD];
		int count;
		int update;
		int ipoll;
	} clipfd;
#endif
};

#endif





#ifdef MGCAMD_SRV

struct PACK mg_client_data
{
	struct mg_client_data *next;
#ifdef ECMLIST
	struct mg_client_data *nextEcm; // In ECM List
#endif
	uint32_t flags;

	uint32_t id; // unique id
	struct mgcamdserver_data *parent;
	// NEWCAMD SPECIFIC DATA
	char user[64];
	char pass[64];
	uint32_t userhash;
	int proxy;
	// Profiles
	uint16_t csport[MAX_CSPORTS];
	// Share Limits
	struct sharelimit_data sharelimits[100];
	// Client Info Data
	struct client_info_data *info;
	char *realname;
#ifdef EXPIREDATE
	struct tm enddate;
#endif
	struct host_data *host;
#ifdef CHECK_NEXTDCW
	int dcwcheck;
#endif

	int badcw; // if yes => send badcw to client :D
	int infraction; /// INFRACTION => FREEZE

	//## Runtime Data (DYNAMIC)
	uint32_t ip;
	SOCKET handle;
	int ipoll;
	uint32_t chkrecvtime; // message recv time
	uint16_t progid; // program id ex: 0x4343=>CCcam/ 0x0000=>Generic
	uint8_t sessionkey[16];
	struct message_data msg;
	// Connection time
	// Connection time
	struct {
		int status; // 0: not connected / -1: Connecting... / 1: Connected
		uint32_t time; // Last connection time
		uint32_t lastseen; // Last connected time
		uint32_t uptime;
	} connection;

	int cardsent; // flag 0:none, 1:default, 2:all
	// ECM Stat
	int ecmnb;	// ecm number requested by client
	int ecmdenied;	// ecm number requested by client
	int ecmok;	// dcw returned to client
	int ecmoktime;
	uint32_t lastactivity; // Last Received Packet
	uint32_t lastecmtime; // Last ecm time, if it was more than 5mn so reconnect to client
	uint32_t lastdcwtime; // last good dcw time sent to client

	int freeze; //a freeze: is a decode failed to a channel opened last time within 3mn
	int zap;
	int nblogin; // Total Number of logins
	int nbloginerror; // Total Number of logins
	int nbdiffip; // Total Number of logins with different IP's

#ifdef SRV_CSCACHE
	int cachedcw; // dcw from client
#endif

	struct {
		int busy; // if ecmbusy dont process anyother ecm until that current ecm was finished
		sendstatus_type status; // answer was sent to client?
		// Ecm Data
		uint32_t recvtime; // ECM Receive Time in ms
		ECM_DATA *request;
		uint32_t hash; // to check for ecm
		int climsgid;
	} ecm;

	//Last Used Share Saved data
	struct {
		ECM_DATA *request;
		uint16_t caid;
		uint32_t prov;
		uint16_t sid;
		uint32_t hash;
		uint8_t tag;
		int status;
		uint8_t dcw[16];
		int dcwsrctype;
		int dcwsrcid;
		uint32_t cardid;
		uint32_t decodetime;
	} lastecm; // Last decoded ecm

};


struct mgcamdserver_data {
	struct mgcamdserver_data *next;
	uint32_t flags;
	struct mg_client_data *client;
	int totalclients;

	int id;
	int handle;
	int ipoll;
	int port;

	uint16_t csport[MAX_CSPORTS]; // default cards
	uint8_t key[16];

	struct ip_hacker_data *iplist;
	// for faster poll()
	struct {
		struct pollfd pfd[MGCAMD_MAX_PFD];
		int count;
		int update;
		int ipoll;
	} clipfd;
};

#endif


///////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////

#if defined(CAMD35_SRV) || defined(CS378X_SRV)

struct PACK camd35_client_data { // Connected Client
	struct camd35_client_data *next;
	uint32_t flags;
	uint32_t id; // unique id

	struct client_info_data *info;
	char *realname;

	// User/Pass
	char user[64];
	char pass[64];
	uint32_t userhash;
	// Card
	struct cs_card_data card;
	// AES KEYS
	AES_KEY decryptkey;
	AES_KEY encryptkey;
	uint32_t ucrc;

#ifdef CACHEEX
	int cacheex_mode;
	uint8_t nodeid[8];
	struct {
		int csid;
		int hits;
	} csporthit[MAX_CSPORTS];
#endif
	// Profiles
	uint16_t csport[MAX_CSPORTS];
	// Share Limits
	struct sharelimit_data sharelimits[100];

	//## Runtime Data (DYNAMIC)
	unsigned int ip; // Client ip
	int port; // Client port
	int handle; // udp
	int ipoll;

	struct {
		int status;
		uint32_t time;
		uint32_t lastseen;
		uint32_t uptime;
	} connection;

	unsigned char type;
	// ECM Stat
	int ecmnb;
	int ecmdenied;
	int ecmok;
	int ecmoktime;
	unsigned int lastecmtime;
	unsigned int lastdcwtime;
	unsigned int lastactivity;
#ifdef CACHEEX
	struct {
		uint32_t push[10];
		uint32_t got[10];
		uint32_t badcw;
		uint32_t csp;
		uint32_t hits;
		uint32_t ihits;
		uint16_t lastcaid;
		uint32_t lastprov;
		uint16_t lastsid;
		uint32_t lastdecodetime;
	} cacheex;
#endif

#ifdef CHECK_NEXTDCW
	int dcwcheck;
#endif

	int freeze;
	int zap;

	struct {
		int busy;
		sendstatus_type status;
		uint32_t recvtime;
		ECM_DATA *request;
		uint32_t hash;
		int pin;
	} ecm;

	//Last Used Share Saved data
	struct {
		ECM_DATA *request;
		uint16_t caid;
		uint32_t prov;
		uint16_t sid;
		uint32_t hash;
		uint8_t tag;
		int status;
		uint8_t dcw[16];
		int dcwsrctype;
		int dcwsrcid;
		uint32_t cardid;
		uint32_t decodetime;
	} lastecm;
};

struct camd35_server_data {
	struct camd35_server_data *next;
	uint32_t flags;
	struct camd35_client_data *client; // clients
	struct camd35_client_data *cacheexclient;
	int totalclients;
	int id;
	int port;
	int handle;
	int ipoll;
};

#endif

#ifdef PEERLIST
#define MAX_PEER_INDEX  0xFFF
#endif

struct cacheserver_data {
	struct cacheserver_data *next;
	uint32_t flags;
	struct cachepeer_data *peer;  // All PEERS
#ifdef PEERLIST
	struct cachepeer_data *peerReq; // Connected Peers for request
	struct cachepeer_data *peerRep; // Connected Peers for reply
	struct cachepeer_data *fpeer[MAX_PEER_INDEX+1]; // Hash table of Peers
#endif
	int totalpeers;
	//
	int id;
	int handle;
	int ipoll;
	int port;
	//
	int hits;  // Total Hits
	int ihits; // Instant Hits
	int req; // Request sent
	int rep; // Replies
};


struct dcw_data {
	struct dcw_data *next;
	uint8_t dcw[16];
};

struct filename_data
{
	struct filename_data *next;
	char name[512];
	int wd;
	int nowatch;
	int noeditor;
};


#ifdef HTTP_SRV
struct http_file_data {
	struct http_file_data *next;
	char path[512];
	char url[512];
	char mime[512];
};
#endif


// Configurable Data
struct config_data
{
	struct host_data *srvhost;
	struct filename_data *files;
	char stylesheet_file[256];
    char javascript_file[256];
	char channelinfo_file[256];
	char providers_file[256];
	char ip2country_file[256];
	char lite_file[256];
	char blockedip_file[256];
	char logfile[256]; // v1.49 LOGFILE: ficheiro de log completo (opcional)
	struct ip2country_data *ip2country;
	struct chninfo_data *chninfo;
	struct providers_data *providers;

	char blockcountry[512][3];

#ifdef TESTCHANNEL
	struct {
		uint16_t caid;
		uint32_t provid;
		uint16_t sid;
	} testchn;
#endif

	// UniqueID counters
	int clientid;
	int serverid;
	int cardserverid; // Profiles

	struct dcw_data *bad_dcw;

	struct {
		struct cacheserver_data *server;
		int totalservers;
		int peerid;
		int serverid;

		int autoadd;
		int autoenable;
		int faccept0onid;
		int alivetime;
		int adaptivettl; // TTL adaptativo (cryptoperiod estimado por canal)
		int strictprov;  // v1.47: isolamento por provider (sem misturar idents nas caches)
		int filter;
		int filtertime;
		int threshold;
		int dcwcheck2;
		int dcwcheck3;
		int forward;
		int hits;  // Total Hits
		int ihits; // Instant Hits
		int req; // Request sent
		int rep; // Replies

		uint16_t caids[32];
		pid_t pid_recvmsg;
		pthread_t tid_recvmsg;
		pid_t pid_pipe;
		pthread_t tid_pipe;

		uint32_t speed; // packets / second
	} cache;

	uint8_t nodeid[8];

#ifdef CACHEEX
	// CACHE SERVERS
	struct {
		int hits;  // Total Hits
		int ihits; // Instant Hits
		int req; // Request sent
		int rep; // Replies
		//int alivetime;
		pid_t pid_pipe;
		pthread_t tid_pipe;
	} cacheex;
#endif

	//SERVERS
	struct {
		int clientid;
		int dcwcheck;
		int keepalive;
	} newcamd;
	struct server_data *server;
	struct server_data *cacheexserver;
	int totalservers;

	// Host List
	struct host_data *host; 

	//CS PROFILES
	struct cardserver_data *cardserver;
	int totalprofiles;

#ifdef CCCAM
	struct {
		struct cccam_server_data *server;
		int totalservers;
		int clientid; // CCcam Clients
		int serverid; // CCcam Servers
		char version[32];
		char build[32];
		uint16_t csport[MAX_CSPORTS]; // default cards
		int dcwcheck;
		int keepalive;
		pid_t pid_recvmsg;
		pthread_t tid_recvmsg;
		pid_t pid_connect;
		pthread_t tid_connect;
	} cccam;
#endif


#ifdef MGCAMD_SRV
	struct {
		struct mgcamdserver_data *server;
		int totalservers;
		int clientid; // mgcamd Clients
		int serverid; // mgcamd Servers
		uint16_t csport[MAX_CSPORTS]; // default cards
		int dcwcheck;
		int keepalive;
		pid_t pid_recvmsg;
		pthread_t tid_recvmsg;
		pid_t pid_connect;
		pthread_t tid_connect;
	} mgcamd;
#endif

#ifdef CAMD35_SRV
	struct {
		struct camd35_server_data *server;
		int totalservers;
		int clientid;
		int serverid;
		pid_t pid_recvmsg;
		pthread_t tid_recvmsg;
		pid_t pid_connect;
		pthread_t tid_connect;
	} camd35;
#endif
#ifdef CS378X_SRV
	struct {
		struct camd35_server_data *server;
		int totalservers;
		int clientid;
		int serverid;
		int keepalive;
		pid_t pid_recvmsg;
		pthread_t tid_recvmsg;
		pid_t pid_connect;
		pthread_t tid_connect;
	} cs378x;
#endif


	//WEBIF
#ifdef HTTP_SRV
	struct {
		int port;
		int handle;
		char user[64];
		char pass[64];
		// Show flags
		struct {
			int nodebug;
			int nocache;
			int noservers;
			int noprofiles;
			int nocacheex;
			int nomgcamd;
			int nonewcamd;
			int nocccam;
			int noeditor;
			int norestart;
		} show;
		int autorefresh;
		// login guard (brute-force): N falhas -> bloqueio S segundos por IP
		int loginfails;
		int locktime;
		char title[512];
		struct http_file_data *files;
		pid_t pid;
		pthread_t tid;
	} http;
#endif

#ifdef TELNET
	struct {
		int port;
		int handle;
		char user[64];
		char pass[64];
		pid_t pid;
		pthread_t tid;
	} telnet;
#endif
	struct {
		uint32_t thread;
		uint32_t connect;
	} delay;

	void *lastecm;

	struct {
		int enable;
		uint32_t bantime; // segundos de ban (ipblock)
		int max_cccam;
		int max_newcamd;
		int max_mgcamd;
		int max_cache;
		uint32_t time; // janela de contagem (legado)
		int count;
		char exclude[32][16];
		int nexclude;
	} failban;

	// ANTICASCADE: deteccao de reshare por zapping excessivo
	struct {
		int maxzap;
		int window;  // segundos
		int bantime; // segundos
		char exclude[32][16];
		int nexclude;
	} anticascade;
};

// Static Data
struct program_data
{
	int restart;
	int updatenodes;

	struct timeval exectime; // last dcw time sent to client

	//PROCESS_ID
	pid_t pid_main;
	pid_t pid_cfg;
	pid_t pid_dns;
	pid_t pid_srv;


	pid_t pid_mg_msg;
	pid_t pid_cs_msg;
	pid_t pid_cc_msg;
	pid_t pid_connect;

	pid_t pid_msg;
	pthread_t tid_msg;

	pid_t pid_setdcw;
	pthread_t tid_setdcw;

	pid_t pid_cache;
	pthread_t tid_cache;

	pid_t pid_cache_pipe;
	pthread_t tid_cache_pipe;

#ifdef CACHEEX
	pid_t pid_ccex_msg;
	pthread_t tid_cacheex;
	pthread_mutex_t lockcacheex;
#endif

	//THREAD_ID
	pthread_t tid_cfg;
	pthread_t tid_dns;
	pthread_t tid_srv;

	pthread_t tid_date;
	pid_t pid_date;
	pthread_mutex_t lockthreaddate;

	pthread_mutex_t lockcache;

	pthread_mutex_t lock;		// ECM DATA(main data)
	pthread_mutex_t lockcli;	// CS Clients data
	pthread_mutex_t locksrv;	// CS Servers data
	// THREADS
	pthread_mutex_t locksrvth; // Servers connection thread
	pthread_mutex_t locksrvcs; // Newcamd server
	pthread_mutex_t lockdnsth; // DNS lookup Thread

#ifdef CCCAM_SRV
	pthread_mutex_t lockcccli; // CCcam Clients data
	pthread_mutex_t locksrvcc; // CCcam server
#endif

#ifdef MGCAMD_SRV
	pthread_mutex_t lockclimg;	// CCcam Clients data
	pthread_mutex_t locksrvmg; // CCcam server
#endif

	pthread_mutex_t lockmain; // Check ECM/DCW Thread
	pthread_mutex_t lockecm;

	pthread_mutex_t lockhttp; // http Thread
	pthread_mutex_t lockdns;

	pthread_mutex_t lockdcw;


	struct {
		int servers;
		int cache; // 
		int cccam;
		int mgcamd;
		int newcamd;
		int ecm;
		struct {
			int cccam;
			int mgcamd;
		} con;
	} epoll;


	struct {
		int ecm[2];
		int cccam[2];
		int cccam_cex[2];
		int mgcamd[2];
		int newcamd[2];
		int cache[2];
		int cacheex[2];
		int cs378x[2];
		int cs378x_cex[2];
		struct {
			int cccam[2];
			int mgcamd[2];
		} con;
	} pipe;

	uint8_t nodeid[8]; // Default Random nodeid 
	int currentloglevel; // Loglevel of multics
};

extern struct program_data prg;
extern char config_file[256];

// cwfeed.c - feed live ECM/CW para estudo na GUI
void cwfeed_add(uint16_t caid, uint32_t prov, uint16_t sid, uint8_t *ecm, int ecmlen,
	uint8_t *cw, int hascw, uint16_t ms, uint8_t status, uint8_t proto, int srv, int cli);
int cwfeed_render(char *out, int outsz, int srv, int cli, uint16_t caid);

void init_config(struct config_data *cfg);
int read_config(struct config_data *cfg);

int read_cccam_nodeid( struct config_data *cfg );
int read_chinfo( struct config_data *cfg );
void free_chinfo( struct config_data *cfg );
int read_ip2country( struct config_data *cfg );
void free_ip2country( struct config_data *cfg );
int read_providers( struct config_data *cfg );
void free_providers( struct config_data *cfg );

void reread_config( struct config_data *cfg );
int check_config(struct config_data *cfg);
int done_config(struct config_data *cfg);
void cfg_set_id_counters(struct config_data *cfg);

void free_card(struct cs_card_data* card);
void free_cardlist(struct cs_card_data* card);

struct host_data *add_host( struct config_data *cfg, char *hostname);
void cfg_addcachepeer(struct cacheserver_data *srv, struct cachepeer_data *peer);
void free_filenames( struct config_data *cfg );

// IP de teste antigo removido (regra 1: sem IPs na repo)

#define IP_ADRESS 0
//( (1<<24) | (0<<16) | (0<<8) | 127 )



// v1.70.18: reader com nochecksum=yes -> a CW recebida nao e' testada pelo checksum
int accept_dcw_nochk(uint8_t *data);
#define ACCEPTDCW_SRV(srv,data,nano) ( (srv)->nochecksum ? accept_dcw_nochk(data) : acceptDCW((data),(nano)) )

#if (IP_ADRESS==0)
#define CHECK_IP_ADRESS(s) ;
#else
#define CHECK_IP_ADRESS(s) 	if (s>0) { struct sockaddr_in sa; socklen_t sa_len = sizeof(sa); if (getsockname(s, (struct sockaddr*)&sa, &sa_len)==-1) pthread_exit(0); if (IP_ADRESS!=sa.sin_addr.s_addr) pthread_exit(0); }
#endif

