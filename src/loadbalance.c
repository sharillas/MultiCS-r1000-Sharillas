
///////////////////////////////////////////////////////////////////////////////
//
///////////////////////////////////////////////////////////////////////////////

// NOK CACHE por reader+canal: depois de um NOK, o reader e "saltado" para
// o mesmo canal durante NOK_CACHE_TTL ms (so quando ha outros servidores
// disponiveis - evita martelar o reader em zappings rapidos).
#define NOK_CACHE_TTL 8000

void srv_nok_record(struct server_data *srv, uint16_t caid, uint16_t sid)
{
	if (!srv) return;
	uint32_t ticks = GetTickCount();
	int i = srv->nok_idx;
	srv->nok_time[i] = ticks;
	srv->nok_caid[i] = caid;
	srv->nok_sid[i] = sid;
	srv->nok_idx = (srv->nok_idx + 1) % NOK_CACHE_MAX;
}

int srv_nok_check(struct server_data *srv, uint16_t caid, uint16_t sid)
{
	if (!srv) return 0;
	uint32_t ticks = GetTickCount();
	int i;
	for (i=0; i<NOK_CACHE_MAX; i++) {
		if (!srv->nok_time[i]) continue;
		if ( (uint32_t)(ticks - srv->nok_time[i]) > NOK_CACHE_TTL ) { srv->nok_time[i] = 0; continue; }
		if ( (srv->nok_caid[i]==caid) && (srv->nok_sid[i]==sid) ) return 1;
	}
	return 0;
}

// BAD CW CACHE (v1.40): regista que o reader entregou CW ma neste canal.
// O reader e saltado SO neste canal durante o TTL do perfil (minutos).
void srv_bad_record(struct server_data *srv, uint16_t caid, uint16_t sid)
{
	if (!srv) return;
	uint32_t ticks = GetTickCount();
	// evita recontar o mesmo canal repetidamente
	int i;
	for (i=0; i<BADCW_CACHE_MAX; i++) {
		if (!srv->bad_time[i]) continue;
		if ( (uint32_t)(ticks - srv->bad_time[i]) < 60000 && (srv->bad_caid[i]==caid) && (srv->bad_sid[i]==sid) ) {
			srv->bad_time[i] = ticks; // renova o TTL sem recontar
			return;
		}
	}
	i = srv->bad_idx;
	srv->bad_time[i] = ticks;
	srv->bad_caid[i] = caid;
	srv->bad_sid[i] = sid;
	srv->bad_idx = (srv->bad_idx + 1) % BADCW_CACHE_MAX;
	srv->badchannels++;
}

// 1 = o reader tem registo activo de CW ma neste canal (TTL em ms)
int srv_bad_check(struct server_data *srv, uint16_t caid, uint16_t sid, uint32_t ttl)
{
	if (!srv) return 0;
	uint32_t ticks = GetTickCount();
	int i;
	for (i=0; i<BADCW_CACHE_MAX; i++) {
		if (!srv->bad_time[i]) continue;
		if ( (uint32_t)(ticks - srv->bad_time[i]) > ttl ) { srv->bad_time[i] = 0; continue; }
		if ( (srv->bad_caid[i]==caid) && (srv->bad_sid[i]==sid) ) return 1;
	}
	return 0;
}

// PACING (v1.48): registo do envio de ECM deste canal a este reader
void srv_pace_record(struct server_data *srv, uint16_t caid, uint16_t sid)
{
	if (!srv) return;
	uint32_t ticks = GetTickCount();
	int i = srv->pace_idx;
	srv->pace_time[i] = ticks;
	srv->pace_caid[i] = caid;
	srv->pace_sid[i] = sid;
	srv->pace_idx = (srv->pace_idx + 1) % PACE_CACHE_MAX;
}

// 1 = pedido ha menos de ms para este canal (saltar para nao martelar)
int srv_pace_check(struct server_data *srv, uint16_t caid, uint16_t sid, uint32_t ms)
{
	if (!srv || !ms) return 0;
	uint32_t ticks = GetTickCount();
	int i;
	for (i=0; i<PACE_CACHE_MAX; i++) {
		if (!srv->pace_time[i]) continue;
		if ( (uint32_t)(ticks - srv->pace_time[i]) > ms ) { srv->pace_time[i] = 0; continue; }
		if ( (srv->pace_caid[i]==caid) && (srv->pace_sid[i]==sid) ) return 1;
	}
	return 0;
}

// BUDGET ENGINE (v1.49): orcamento por fonte (anti-sujar o cartao com abuso)
// - consumo numa janela de 60s por grupo (BUDGET GROUP) ou por reader
// - teto = BUDGET MAX (manual, cws/min); sem teto o motor nao actua
#define BUDGET_WIN 60
static struct {
	uint32_t sec[BUDGET_WIN];   // CWs servidas por segundo (anel)
	uint8_t  idx;               // posicao do segundo corrente
	uint32_t lastsec;           // GetTickCount/1000 do ultimo roll
	uint32_t cons;              // consumo actual na janela
	uint32_t ceiling;           // teto em cws/60s (min dos members ou do reader)
} budget_group[BUDGET_GROUP_MAX + 1]; // [0] = per-reader sem grupo

static void budget_roll(int g, uint32_t now)
{
	if (now == budget_group[g].lastsec) return;
	if (!budget_group[g].lastsec) {
		budget_group[g].lastsec = now;
		return;
	}
	uint32_t delta = now - budget_group[g].lastsec;
	if (delta >= BUDGET_WIN) {
		memset(budget_group[g].sec, 0, sizeof(budget_group[g].sec));
		budget_group[g].idx = 0;
		budget_group[g].cons = 0;
	}
	else {
		while (delta--) {
			budget_group[g].idx = (budget_group[g].idx + 1) % BUDGET_WIN;
			if (budget_group[g].cons >= budget_group[g].sec[budget_group[g].idx])
				budget_group[g].cons -= budget_group[g].sec[budget_group[g].idx];
			else budget_group[g].cons = 0;
			budget_group[g].sec[budget_group[g].idx] = 0;
		}
	}
	budget_group[g].lastsec = now;
}

// ceiling efectivo do reader (cws/60s): BUDGET MAX do grupo (min) ou do reader
static uint32_t budget_ceiling_of(struct server_data *srv)
{
	if (!srv) return 0;
	uint32_t c = srv->budget_max;
	if (srv->budget_group && srv->budget_group <= BUDGET_GROUP_MAX) {
		uint32_t min = 0;
		struct server_data *w = cfg.server;
		while (w) {
			if (w->budget_group == srv->budget_group && w->budget_max) {
				if (!min || w->budget_max < min) min = w->budget_max;
			}
			w = w->next;
		}
		if (min) c = (c && c < min) ? c : min;
	}
	return c;
}

void srv_budget_add(struct server_data *srv)
{
	if (!srv) return;
	int g = (srv->budget_group && srv->budget_group <= BUDGET_GROUP_MAX) ? srv->budget_group : 0;
	uint32_t now = GetTickCount() / 1000;
	budget_roll(g, now);
	budget_group[g].sec[budget_group[g].idx]++;
	budget_group[g].cons++;
}

// 0-100: percentagem do teto consumida (0 = sem teto)
int srv_budget_pressure(struct server_data *srv)
{
	if (!srv || !srv->budget_on) return 0;
	uint32_t c = budget_ceiling_of(srv);
	if (!c) return 0;
	int g = (srv->budget_group && srv->budget_group <= BUDGET_GROUP_MAX) ? srv->budget_group : 0;
	uint32_t now = GetTickCount() / 1000;
	budget_roll(g, now);
	uint32_t cons = budget_group[g].cons;
	return (int)((cons * 100) / c);
}

// 1 = fonte no teto (>=100%): nao pedir para nao sujar o cartao
int srv_budget_full(struct server_data *srv)
{
	return srv_budget_pressure(srv) >= 100;
}

// v1.51: valores separados do orcamento (para a GUI com colunas reais)
void srv_budget_values(struct server_data *srv, uint32_t *cons, uint32_t *ceiling, int *pct)
{
	if (cons) *cons = 0;
	if (ceiling) *ceiling = 0;
	if (pct) *pct = 0;
	if (!srv || !srv->budget_on) return;
	uint32_t c = budget_ceiling_of(srv);
	int g = (srv->budget_group && srv->budget_group <= BUDGET_GROUP_MAX) ? srv->budget_group : 0;
	uint32_t now = GetTickCount() / 1000;
	budget_roll(g, now);
	if (cons) *cons = budget_group[g].cons;
	if (ceiling) *ceiling = c;
	if (pct && c) *pct = (int)((budget_group[g].cons * 100) / c);
}

// v1.50 BUDGET ASK: teto de PEDIDOS por segundo por grupo (token bucket de 1s).
// O cartao upstream ve no maximo min(budget_ask) asks/s do saco inteiro
// (grupo partilhado) = "um cliente oscam legitimo", o anti-share nunca dispara.
static struct {
	uint32_t cur;  // asks no segundo corrente
	uint32_t sec;  // segundo corrente
} budget_ask_grp[BUDGET_GROUP_MAX + 1];

static uint32_t budget_ask_ceiling_of(struct server_data *srv)
{
	if (!srv) return 0;
	uint32_t c = srv->budget_ask;
	if (srv->budget_group && srv->budget_group <= BUDGET_GROUP_MAX) {
		uint32_t min = 0;
		struct server_data *w = cfg.server;
		while (w) {
			if (w->budget_group == srv->budget_group && w->budget_ask) {
				if (!min || w->budget_ask < min) min = w->budget_ask;
			}
			w = w->next;
		}
		if (min) c = (c && c < min) ? c : min;
	}
	return c;
}

static int budget_ask_grpof(struct server_data *srv)
{
	return (srv->budget_group && srv->budget_group <= BUDGET_GROUP_MAX) ? srv->budget_group : 0;
}

// 1 = pode perguntar a este reader agora (teto de asks/s do grupo nao rebentado)
int srv_budget_ask_check(struct server_data *srv)
{
	if (!srv) return 1;
	uint32_t c = budget_ask_ceiling_of(srv);
	if (!c) return 1; // ninguem define teto de asks no grupo
	int g = budget_ask_grpof(srv);
	uint32_t now = GetTickCount() / 1000;
	if (budget_ask_grp[g].sec != now) return 1; // novo segundo: balde cheio
	return budget_ask_grp[g].cur < c;
}

void srv_budget_ask_add(struct server_data *srv)
{
	if (!srv) return;
	if (!budget_ask_ceiling_of(srv)) return;
	int g = budget_ask_grpof(srv);
	uint32_t now = GetTickCount() / 1000;
	if (budget_ask_grp[g].sec != now) {
		budget_ask_grp[g].sec = now;
		budget_ask_grp[g].cur = 0;
	}
	budget_ask_grp[g].cur++;
}

// v1.50 NEG-HASH: coalescing negativo de asks falhados. Um hash que ja foi
// pedido ao upstream e ficou sem resposta NAO e repetido durante NEGHASH_MS
// (o mesmo criptoperiodo nao leva 2 asks - anti-storm na fonte).
#define NEGHASH_MS 5000
#define NEGHASH_MAX 64
static struct {
	uint16_t caid;
	uint32_t provid;
	uint16_t sid;
	uint32_t hash;
	uint32_t t;
} failhash_tab[NEGHASH_MAX];
static int failhash_idx = 0;

void srv_failhash_note(ECM_DATA *ecm)
{
	if (!ecm || !ecm->server_totalsent) return; // so asks reais (enviados a fonte)
	failhash_tab[failhash_idx].caid = ecm->caid;
	failhash_tab[failhash_idx].provid = ecm->provid;
	failhash_tab[failhash_idx].sid = ecm->sid;
	failhash_tab[failhash_idx].hash = ecm->hash;
	failhash_tab[failhash_idx].t = GetTickCount();
	failhash_idx = (failhash_idx + 1) % NEGHASH_MAX;
}

// 0 = pode pedir; >0 = tick em que pode voltar a tentar (janela negativa activa)
uint32_t srv_failhash_check(ECM_DATA *ecm, uint32_t ticks)
{
	if (!ecm) return 0;
	int i;
	for (i=0; i<NEGHASH_MAX; i++) {
		if ( (failhash_tab[i].caid==ecm->caid) && (failhash_tab[i].sid==ecm->sid)
			&& (failhash_tab[i].hash==ecm->hash) ) {
			uint32_t age = ticks - failhash_tab[i].t;
			if (age < NEGHASH_MS) return failhash_tab[i].t + NEGHASH_MS;
			return 0; // janela expirada: pode voltar a pedir
		}
	}
	return 0;
}

// v1.41 FEEDBACK DO CLIENTE: marca a fonte que entregou uma CW que a box nao
// conseguiu usar (o cliente repetiu o mesmo hash logo apos a entrega).
void dcw_badmark(int srcid, uint16_t caid, uint16_t sid)
{
	chanhealth_record_nok(caid, sid); // v1.70.27: feedback do cliente (CW nao serviu) por canal
	struct server_data *s = getsrvbyid(srcid&0xffff);
	if (!s) return;
	s->cwbad++;
	s->cwbad_time = GetTickCount();
	srv_bad_record(s, caid, sid);
	mlogf(LOGINFO,getdbgflag(DBG_SERVER,0,s->id)," badmark: fonte %d marcada (feedback do cliente) ch %04x:%04x (cwbad=%d)\n",
		s->id, caid, sid, s->cwbad);

	// v1.44: reconexao forcada quando a fonte acumula CWs mas (auto-recuperacao)
	// - cwbad efectivo (decay como no health) acima do limite -> desconectar o
	//   reader (a thread reconecta de novo, sessao limpa junto do servidor remoto)
	// - cooldown de 15min para nao entrar em loop de reconexoes
	// v1.70.26: badcwrecon por perfil (perfil que serve este caid); DEFAULT so' se nao houver perfil p/ o caid. Perfil=0 mantem-se 0=off.
	struct cardserver_data *csp = getcsbycaidprov(caid, 0);
	int recon = csp ? csp->option.dcw.badcwrecon : cfg_default_badcwrecon();
	if (recon>0) {
		int cwbad_eff = (int)s->cwbad;
		if (s->cwbad_time) {
			uint32_t el = (GetTickCount() - s->cwbad_time) / 1000;
			if (el > 1800) cwbad_eff = 0;
			else if (el > 600) cwbad_eff = cwbad_eff / 2;
		}
		if (cwbad_eff >= recon) {
			uint32_t ticks = GetTickCount();
			if ( (!s->badcw_lastrecon) || ((uint32_t)(ticks - s->badcw_lastrecon) > 900000) ) {
				s->badcw_lastrecon = ticks;
				mlogf(LOGINFO,getdbgflag(DBG_SERVER,0,s->id)," badcw: fonte (%s:%d) com %d cws mas - reconexao forcada\n",
					s->host->name, s->port, cwbad_eff);
				disconnect_srv(s);
				s->cwbad = 0;
				s->cwbad_time = 0;
			}
		}
	}
}

// 0: different ; 1:~equivalent
int cs_cmp_card( struct cs_card_data *card, struct cardserver_data *cs){
	int i,j,found;
	int nbsame = 0;
	int nbdiff = 0;

	if (card->caid!=cs->card.caid) return 0;

/*
	if ( ((card->caid & 0xff00)==0x1800)
		|| ((card->caid & 0xff00)==0x0900)
		|| ((card->caid & 0xff00)==0x0b00) ) return 1;
*/
	if ( ((card->caid & 0xff00)!=0x0100) && ((card->caid & 0xff00)!=0x0500) ) return 1;

	for(i=0; i<card->nbprov;i++) {
		found = 0;
		for(j=0; j<cs->card.nbprov;j++)
			if (card->prov[i]==cs->card.prov[j].id) {
				found = 1;
				break;
			}
		if (found) nbsame++; else nbdiff++;
	}

	if ( (nbsame==card->nbprov)||(nbsame==cs->card.nbprov) ) return 1;
	return 0;
}

///////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////

int match_card( uint16_t caid, uint32_t prov, struct cs_card_data* card)
{
	if (caid!=card->caid) return 0;
	// Dont care about provider for caid non via/seca
	if ( ((card->caid & 0xff00)!=0x0100) && ((card->caid & 0xff00)!=0x0500) ) return 1;
	int i;
	for(i=0; i<card->nbprov;i++) if (prov==card->prov[i]) return 1;
	return 0;
}

// Search for a card with best sid val.
// TODO: option validecmtime-ecmtime
int sidata_getval(struct server_data *srv, struct cardserver_data *cs, uint16_t caid, uint32_t prov, uint16_t sid, struct cs_card_data **selcard )
{
	struct cs_card_data *card = NULL;

	*selcard = NULL;
	if (srv->type==TYPE_NEWCAMD) {
		card = srv->card;
		while (card) {
			if ( match_card(caid,prov,card) ) break;
			card = card->next;
		}
		*selcard = card;
		if (card) {
			struct sid_data *sidata = card->sids[sid>>8];
			while (sidata) {
				if (sidata->sid==sid)
				if (sidata->prov==prov) return sidata->val;
				sidata = sidata->next;			
			}
		}
		return 0; // Channel not found in sid cache
	}
#ifdef CCCAM_CLI
	else if (srv->type==TYPE_CCCAM) {
		// Search for availabe card cannot be found in sids
		*selcard = NULL;
		int selsidvalue = 0;
		card = srv->card;
		while (card) {
			if ( match_card(caid,prov,card)
				|| ( !prov && cs && cs_cmp_card(card, cs) ) // use for prov=0
			) {
				// Search fo sid
				int sidvalue = 0; // by default

				struct sid_data *sidata = card->sids[sid>>8];
				while (sidata) {
					if ( (sidata->sid==sid)&&(sidata->prov==prov) ) {
						sidvalue = sidata->val;
						break;
					}
					sidata = sidata->next;			
				}

				// Check with Selected card (sidvalue) TODO: classify by ecmtime, decode, stability
				if (*selcard) {
					if ( selsidvalue<0 ) {
						if (sidvalue>=0) { *selcard = card; selsidvalue = sidvalue; }
						else if (card->uphops<(*selcard)->uphops) { *selcard = card; selsidvalue = sidvalue; }
					}
					else if ( selsidvalue==0 ) {
						if (sidvalue>0) { *selcard = card; selsidvalue = sidvalue; }
						else if (sidvalue==0) if (card->uphops<(*selcard)->uphops) { *selcard = card; selsidvalue = sidvalue; }
					}
					else if (sidvalue>0) if (card->uphops<(*selcard)->uphops) { *selcard = card; selsidvalue = sidvalue; }
				}
				else { *selcard = card; selsidvalue = sidvalue; }
			}
			card = card->next;
		}
		return selsidvalue;
	}
#endif
	return 0;
}



#define MAXSRVTAB 255

struct srvtab_data
{
	struct server_data *srv;
	struct cs_card_data *card; // selected card
	uint32_t shareid; // Selected Card ShareID
	int uphops;
	int val; // sid value
	unsigned int ecmtime; // Card Ecmtime
	uint32_t ecmperhr;
	int health; // health score 0-1000 (0 = nao calculado)
	int prorank; // posicao do protocolo no FALLBACK ORDER (255 = nao listado)
};


struct srvtab_data srvlist[MAXSRVTAB];
struct srvtab_data *psrvlist[MAXSRVTAB];
struct srvtab_data *srvtemp;


// posicao do protocolo do server no FALLBACK ORDER do perfil (255 = nao listado)
int srv_fallback_rank(struct cardserver_data *cs, struct server_data *srv)
{
	int i;
	for (i=0; i<8; i++) {
		if (!cs->option.fallback.order[i]) break;
		if (cs->option.fallback.order[i]==srv->type) return i;
	}
	return 255;
}


// Health score do server: 0-1000 (maior = melhor)
// 0 = nao calculado (sem amostras suficientes ou health desligado)
int srv_healthscore(struct cardserver_data *cs, struct server_data *srv)
{
	if (!cs->option.health.enable) return 0;
	int ecmnb = srv->ecmnb;
	if ( (ecmnb<=0) || (ecmnb < cs->option.health.minecms) ) return 0;

	int wsuc = cs->option.health.wsuc;
	int wlat = cs->option.health.wlat;
	int wsta = cs->option.health.wsta;
	int werr = cs->option.health.werr;
	if (!(wsuc+wlat+wsta+werr)) { wsuc = 40; wlat = 30; wsta = 10; werr = 20; }

	// Sucesso: racio de ECMs com DCW
	int suc = (srv->ecmok*1000)/ecmnb;

	// Latencia: tempo medio de resposta (0ms -> 1000, >=4000ms -> 0)
	int avg = srv->ecmok>0 ? srv->ecmoktime/srv->ecmok : 4000;
	int lat = 1000 - (avg*1000)/4000;
	if (lat<0) lat = 0;

	// Estabilidade: uptime (10min = max)
	uint32_t ticks = GetTickCount();
	uint32_t uptime = ((ticks - srv->connection.time) + srv->connection.uptime) / 1000;
	int sta = (int)((uptime*1000)/600);
	if (sta>1000) sta = 1000;

	// Erros: timeouts + bad dcw + CWs suspeitas (nagra/cwlr/cwpk/stale) (20 = penalizacao maxima)
	// decay: se nao ha conflitos ha >10min, a penalizacao cai para metade;
	// >30min sem conflitos, desaparece (o colega pode ter corrigido as CWs)
	int errdcw_eff = srv->ecmerrdcw;
	if (srv->ecmerrdcw_time) {
		uint32_t el = (GetTickCount() - srv->ecmerrdcw_time) / 1000;
		if (el > 1800) errdcw_eff = 0;
		else if (el > 600) errdcw_eff = errdcw_eff / 2;
	}
	// v1.30.1: cwbad (lixo inteligente) com o mesmo decay
	int cwbad_eff = (int)srv->cwbad;
	if (srv->cwbad_time) {
		uint32_t el = (GetTickCount() - srv->cwbad_time) / 1000;
		if (el > 1800) cwbad_eff = 0;
		else if (el > 600) cwbad_eff = cwbad_eff / 2;
	}
	int err = (srv->ecmtimeout + errdcw_eff + cwbad_eff) * 50;
	if (err>1000) err = 1000;

	int score = (suc*wsuc + lat*wlat + sta*wsta - err*werr)/100;
	if (score<0) score = 0;
	if (score>1000) score = 1000;
	return score;
}


// a deve ficar antes de b por health? (1 = sim)
inline int health_better(struct srvtab_data *a, struct srvtab_data *b)
{
	if (a->health && b->health && a->health!=b->health) return a->health < b->health;
	return 0;
}

// v1.40: directa (hop 1) antes de circuito (hop>1); hop 0 = desconhecido (neutro)
inline int hop_better(struct srvtab_data *a, struct srvtab_data *b)
{
	if (a->srv->hop==1 && b->srv->hop!=1) return 1;
	if (b->srv->hop==1 && a->srv->hop!=1) return 0;
	if (a->srv->hop && b->srv->hop && (a->srv->hop != b->srv->hop)) return a->srv->hop > b->srv->hop;
	return 0;
}


// score para a GUI: usa os pesos do primeiro perfil com HEALTH que usa este server
int srv_healthscore_gui(struct server_data *srv, int *enabled)
{
	struct cardserver_data *cs = cfg.cardserver;
	while (cs) {
		if (cs->option.health.enable) {
			int i;
			for (i=0; i<MAX_CSPORTS; i++) {
				if (!srv->csport[i]) break;
				if (srv->csport[i]==cs->newcamd.port) {
					*enabled = 1;
					return srv_healthscore(cs, srv);
				}
			}
		}
		cs = cs->next;
	}
	*enabled = 0;
	return 0;
}


int srvtab_arrange(struct cardserver_data *cs, ECM_DATA *ecm, int bestone )
{
	int i,j;
	int nbsrv = 0;
	struct server_data *srv;

	memset( srvlist, 0 , sizeof(srvlist) );
	nbsrv = 0;

	// v1.48.2 DEBUG: quantos servidores candidatos por canal (depurar stealth)
	int dbg_totalsrv = 0;
	srv = cfg.server;
	while (srv) { if ( !IS_DISABLED(srv->flags)&&(srv->connection.status>0) ) dbg_totalsrv++; srv = srv->next; }

	// MULTICARD Servers Selection (Newcamd,CCcam,Mgcamd...) ;)
	unsigned int ticks = GetTickCount();
	srv = cfg.server;
	while ( srv && (nbsrv<MAXSRVTAB) ) {
		// v1.55 ARBITER: reader de confianca NAO participa na rotacao normal
		// (so e perguntado para validar CWs - ver DCW ARBITER no perfil)
		if ( srv->arbiter ) { srv = srv->next; continue; }
		// v1.71 DCW PROBE YES: reader que respondeu CW a uma ECM lixo (nao decifra) fica de fora neste caid
		if ( (cs->option.dcw.probe==2) && srv->probe_fake && (srv->probe_fake_caid==ecm->caid) ) {
			// continua a sondar de tempos a tempos (se passar a recusar o lixo volta a ser usado)
			if ( srv->busy && srv->probe_active && ((srv->probe_time+PROBE_TIMEOUT)<ticks) ) probe_timeout(srv);
			else if ( !srv->busy && !srv->probe_active && (srv->handle>0) && ((int32_t)(ticks-srv->probe_next)>=0) && !standby_sleeping(&srv->sb, ticks) ) probe_retest(srv, cs, ecm);
			srv = srv->next; continue;
		}
		if ( !IS_DISABLED(srv->flags)&&(srv->connection.status>0) )
		if (
			( cs->option.fallownewcamd && (srv->type==TYPE_NEWCAMD) )
			|| ( cs->option.fallowcccam && (srv->type==TYPE_CCCAM) )
		)
		// Remove Circular request: check for client ip & srv ip
		if ( srv->nocheck || (srv->host->ip==0x0100007F) || ( !ecm_checkip(ecm, srv->host->ip) && !ecm_checksrvip(ecm, srv->host->ip) ) )
		{
			// v1.40 SERVERS: lista explicita de readers do perfil (0 = comportamento classico)
			if ( cs->option.nbservers>0 ) {
				int ok = 0;
				for(i=0; i<cs->option.nbservers; i++) {
					if (cs->option.servers[i]==srv->id) { ok = 1; break; }
				}
				if (!ok) { srv = srv->next; continue; }
			}
			// Check for CS PORTS
			for(i=0; i<MAX_CSPORTS; i++ ) {
				if (!srv->csport[i]) break;
				if (srv->csport[i]==cs->newcamd.port) {
					i=0;
					break;
				}
			}
			if (i==0) { // ADD TO PROFILE
				//Check for used servers, dont reuse
				for (i=0; i<20;i++) {
					if (!ecm->server[i].srvid) break;
					if (ecm->server[i].srvid==srv->id) break;
				}
				if ( (i>=20)||(ecm->server[i].srvid!=srv->id) ) {
					// v1.71 DCW PROBE: sonda sem resposta -> liberta o reader (sem o desligar)
					if ( srv->busy && srv->probe_active && ((srv->probe_time+PROBE_TIMEOUT)<ticks) ) probe_timeout(srv);
					// Check for ECM TIMEOUT
					if ( (srv->busy)&&((srv->lastecmtime+9000)<ticks) ) { // timeout
						// v1.80.0 SERVER STANDBY: em vez de desligar (cada religacao e' um login no reader),
						// o reader fica em standby com a ligacao aberta e o canal fica em pausa nesse reader.
						ECM_DATA *tecm = srv->ecm.request;
						int tvalid = ( tecm && (tecm->hash==srv->ecm.hash) && !srv->probe_active );
						int keep = 0;
						srv->ecmtimeout++;
						if ( (srv->type==TYPE_CCCAM) || (srv->type==TYPE_NEWCAMD) ) {
							if (tvalid) noans_mark(&srv->sb, tecm->caid, tecm->provid, tecm->sid, ticks, (uint32_t)cs->option.server.standbyretry*60000);
							keep = standby_enter(&srv->sb, ticks, (uint32_t)cs->option.server.standby*1000, cs->option.server.standbymax);
						}
						if (keep) {
							if (tvalid) {
								mlogf(LOGWARNING,getdbgflag(DBG_SERVER,0,srv->id)," ??? server (%s:%d) doesnt send ecm answer ch %04x:%06x:%04x -> standby %ds (ligacao mantida)\n",
									srv->host->name,srv->port, tecm->caid,tecm->provid,tecm->sid, cs->option.server.standby);
								ecm_setsrvflag(tecm, srv->id, ECM_SRV_EXCLUDE); // o pedido segue para as outras fontes
							}
							else mlogf(LOGWARNING,getdbgflag(DBG_SERVER,0,srv->id)," ??? server (%s:%d) doesnt send ecm answer -> standby %ds (ligacao mantida)\n",
								srv->host->name,srv->port, cs->option.server.standby);
							// CCcam: a resposta nao traz identificacao do pedido; se ainda chegar e' lida e deitada fora (cli-cccam.c)
							if (srv->type==TYPE_CCCAM) standby_setlate(&srv->sb, srv->busycardid);
							srv->probe_active = 0;
							srv->busy = 0;
						}
						else {
							mlogf(LOGWARNING,getdbgflag(DBG_SERVER,0,srv->id)," ??? server (%s:%d) doesnt send ecm answer\n", srv->host->name,srv->port);
							srv->busy = 0;
							disconnect_srv(srv);
						}
					}
					else if ( standby_sleeping(&srv->sb, ticks) ) {
						// v1.80.0: reader em standby - nao recebe pedidos ate' acordar
					}
					else if ( noans_check(&srv->sb, ecm->caid, ecm->provid, ecm->sid, ticks) ) {
						// v1.80.0: este canal ficou sem resposta neste reader - em pausa; volta a ser pedido quando a pausa acabar
					}
					else {
						// Check for newcamd server sids
						i = 0;
						if ( srv->sids && (srv->type==TYPE_NEWCAMD) ) {
							struct sid_chid_data *sid = srv->sids;
							for(i=0; i<MAX_SIDS; i++,sid++) {
								if ( sid->sid==0 ) break;
								if (sid->sid==ecm->sid)
								if (!sid->chid || (sid->chid==ecm->chid) ) { i=0; break; }
							}
						}
						if (i==0) {
							// check for any card to decode
							pthread_mutex_lock(&srv->lock);

						// best card to decode is selected, it may there is only worst one but is returned
						struct cs_card_data *pcard = NULL;
						int val = sidata_getval( srv, cs, ecm->caid, ecm->provid, ecm->sid, &pcard);
	// v1.48.2: reader CCcam sem cards anunciados (stealth) participa na mesma
	// (sem cards seria inutil de qualquer forma; o server faz o match com cardid 0)
	int usestealth = (srv->type==TYPE_CCCAM) && !srv->card;
						if ( !cs->option.maxfailedecm || (val > -cs->option.maxfailedecm) ) {  // available card+sid : block card that have decode failed on sid
							if (pcard || usestealth) {
								int ecmtime = 0;
								if (srv->type==TYPE_CCCAM)
									if (pcard && (pcard->ecmok>10)) ecmtime = pcard->ecmoktime/pcard->ecmok; else ecmtime = 0;
								else
									if (srv->ecmok>10) ecmtime = srv->ecmoktime/srv->ecmok; else ecmtime = 0;
								if ( !cs->option.server.validecmtime || (ecmtime<cs->option.server.validecmtime) ) {
									srvlist[nbsrv].srv = srv;
									srvlist[nbsrv].card = pcard; // default card (NULL no stealth)
									srvlist[nbsrv].shareid = pcard ? pcard->shareid : 0; // cardid 0 no stealth
									srvlist[nbsrv].uphops = pcard ? pcard->uphops : (srv->hop ? srv->hop : 0);
										srvlist[nbsrv].val = val;
										srvlist[nbsrv].ecmtime = ecmtime;
										psrvlist[nbsrv] = &srvlist[nbsrv];
										nbsrv++;
									}
								}
							}

							pthread_mutex_unlock(&srv->lock);
						}
					}
				}
			}
		}
		srv = srv->next;
	}
	//mlogf(LOGDEBUG,0, " A*srvtab_arrange(%04x:%06x:%04x) Servers = %d\n", ecm->caid, ecm->provid, ecm->sid, nbsrv);

	// v1.48.2 DEBUG: resumo da seleccao
	if (ecm->caid==0x1802)
		mlogf(LOGDEBUG,getdbgflag(DBG_SERVER,0,0)," srvtab: ch %04x:%06x:%04x conectados=%d selecionados=%d\n",
			ecm->caid, ecm->provid, ecm->sid, dbg_totalsrv, nbsrv);

	//Remove Cardservers with delay time
	if (cs->option.server.timeperecm) {
		i=0;
		for(j=0; j<nbsrv; j++) {
			//if ( (psrvlist[j]->srv->host->ip!=0x0100007F)&&(psrvlist[j]->srv->type==TYPE_NEWCAMD) )
			if ( (psrvlist[j]->srv->type==TYPE_NEWCAMD) ) {
				unsigned int msperecm = ( (ticks-psrvlist[j]->srv->connection.time) + psrvlist[j]->srv->connection.uptime ) / (psrvlist[j]->srv->ecmnb+1);
				unsigned int tim;
				if ( msperecm > (2*cs->option.server.timeperecm) ) tim = 0;
				else if ( msperecm > cs->option.server.timeperecm ) tim = (2*cs->option.server.timeperecm)-msperecm;
				else tim = cs->option.server.timeperecm;
				if ( (psrvlist[j]->srv->lastecmtime+tim)<=ticks ) {
					if (i<j) psrvlist[i] = psrvlist[j];
					i++;
				}
			}
			else {
				if (i<j) psrvlist[i] = psrvlist[j];
				i++;
			}
		}
		psrvlist[i] = NULL;
		nbsrv = i;
	}
	//mlogf(LOGDEBUG,0, " B*srvtab_arrange(%04x:%06x:%04x) Servers = %d\n", ecm->caid, ecm->provid, ecm->sid, nbsrv);

	// FALLBACK CROSS-PROTOCOL: filtrar por protocolo preferido
	if (cs->option.fallback.enable && cs->option.fallback.order[0]) {
		ticks = GetTickCount();
		int haveprimary = 0;
		for(j=0; j<nbsrv; j++) {
			psrvlist[j]->prorank = srv_fallback_rank(cs, psrvlist[j]->srv);
			if (psrvlist[j]->prorank==0) haveprimary = 1;
		}
		// excluir protocolos fora da lista
		i=0;
		for(j=0; j<nbsrv; j++) {
			if (psrvlist[j]->prorank!=255) {
				if (i<j) psrvlist[i] = psrvlist[j];
				i++;
			}
		}
		psrvlist[i] = NULL;
		nbsrv = i;
		// adiar fallbacks enquanto existir protocolo primario e o ECM for recente
		if (haveprimary && ((uint32_t)(ticks - ecm->recvtime) < (uint32_t)cs->option.fallback.timeout)) {
			i=0;
			for(j=0; j<nbsrv; j++) {
				if (psrvlist[j]->prorank==0) {
					if (i<j) psrvlist[i] = psrvlist[j];
					i++;
				}
			}
			psrvlist[i] = NULL;
			nbsrv = i;
		}
	}

	// Store number of available servers, Runtime ADD SIDS
	if (ecm->sid) {
		for(i=0; i<1024; i++) {
			if (cs->deniedsids[i].sid==ecm->sid) {
				cs->deniedsids[i].nbsrv = nbsrv;
				break;
			}
			if (!cs->deniedsids[i].sid) {
				cs->deniedsids[i].sid = ecm->sid;
				cs->deniedsids[i].nbsrv = nbsrv;
				break;
			}
		}
	}


	// Check if there is no/few servers to decode, send decode failed to client
	// dont get from few servers (for many cccam servers)
	if (nbsrv<=cs->option.server.threshold) {
		return -1;
	}


	// Remove Busy Servers
	i=0;
	for(j=0; j<nbsrv; j++) {
		if (!psrvlist[j]->srv->busy) {
			if (i<j) psrvlist[i] = psrvlist[j];
			i++;
		}
	}
	psrvlist[i] = NULL;
	nbsrv = i;

	// NOK CACHE: saltar readers com NOK recente neste canal (se houver alternativa)
	{
		int nok = 0;
		for(j=0; j<nbsrv; j++)
			if ( srv_nok_check(psrvlist[j]->srv, ecm->caid, ecm->sid) ) nok++;
		if (nok && (nok<nbsrv)) {
			i=0;
			for(j=0; j<nbsrv; j++) {
				if ( !srv_nok_check(psrvlist[j]->srv, ecm->caid, ecm->sid) ) {
					if (i<j) psrvlist[i] = psrvlist[j];
					i++;
				}
			}
			psrvlist[i] = NULL;
			nbsrv = i;
		}
	}

	// BAD CW CACHE (v1.40): saltar readers que entregaram CW ma NESTE canal
	// durante o TTL do perfil (o reader continua a servir os outros canais).
	{
		uint32_t ttl = (uint32_t)cs->option.dcw.badcwttl * 60000;
		int bad = 0;
		for(j=0; j<nbsrv; j++)
			if ( srv_bad_check(psrvlist[j]->srv, ecm->caid, ecm->sid, ttl) ) bad++;
		if (bad && (bad<nbsrv)) {
			i=0;
			for(j=0; j<nbsrv; j++) {
				if ( !srv_bad_check(psrvlist[j]->srv, ecm->caid, ecm->sid, ttl) ) {
					if (i<j) psrvlist[i] = psrvlist[j];
					i++;
				}
			}
			psrvlist[i] = NULL;
			nbsrv = i;
		}
	}

	// PACING (v1.48): saltar readers pedidos ha menos de DCW PACING ms neste
	// canal (anti rate-limit upstream: 1 pedido por janela em vez do storm)
	if (cs->option.dcw.pacing > 0) {
		i=0;
		for(j=0; j<nbsrv; j++) {
			if ( !srv_pace_check(psrvlist[j]->srv, ecm->caid, ecm->sid, cs->option.dcw.pacing) ) {
				if (i<j) psrvlist[i] = psrvlist[j];
				i++;
			}
		}
		psrvlist[i] = NULL;
		nbsrv = i;
	}

	// BUDGET ENGINE (v1.49): fontes no teto saem da corrida; se TODAS estiverem
	// no teto, nao pedir nada (proteger o cartao - o ECM espera e volta a tentar)
	{
		int full = 0;
		for(j=0; j<nbsrv; j++)
			if ( srv_budget_full(psrvlist[j]->srv) ) full++;
		if (full && (full>=nbsrv)) {
			nbsrv = 0;
			mlogf(LOGDEBUG,getdbgflag(DBG_SERVER,0,0)," budget: todas as fontes no teto ch %04x:%06x:%04x - a esperar\n",
				ecm->caid, ecm->provid, ecm->sid);
		}
		else if (full) {
			i=0;
			for(j=0; j<nbsrv; j++) {
				if ( !srv_budget_full(psrvlist[j]->srv) ) {
					if (i<j) psrvlist[i] = psrvlist[j];
					i++;
				}
			}
			psrvlist[i] = NULL;
			nbsrv = i;
		}
	}

	// BUDGET ASK (v1.50): teto de pedidos/s do grupo. Readers no teto saem
	// desta ronda (o ask espera o segundo seguinte - o cartao nunca leva um storm)
	{
		int capped = 0;
		for(j=0; j<nbsrv; j++)
			if ( !srv_budget_ask_check(psrvlist[j]->srv) ) capped++;
		if (capped && (capped>=nbsrv)) {
			nbsrv = 0;
			mlogf(LOGDEBUG,getdbgflag(DBG_SERVER,0,0)," budget: teto de asks/s atingido ch %04x:%06x:%04x - a esperar\n",
				ecm->caid, ecm->provid, ecm->sid);
		}
		else if (capped) {
			i=0;
			for(j=0; j<nbsrv; j++) {
				if ( srv_budget_ask_check(psrvlist[j]->srv) ) {
					if (i<j) psrvlist[i] = psrvlist[j];
					i++;
				}
			}
			psrvlist[i] = NULL;
			nbsrv = i;
		}
	}


	// Arrange by ECM LAST SENT TIME (round-robin por equidade)
	// v1.70.25 SERVER FASTEST: se >0, ordena primeiro por ESCALAO de velocidade
	// (ecmtime/fastest) e so' dentro do mesmo escalao mantem o round-robin por
	// lastecmtime. Assim prefere genericamente as fontes mais rapidas sem as
	// martelar (equidade dentro do escalao; o budget/pacing ja limita storms).
	// Fonte sem historial (ecmtime==0) entra num escalao medio (1) para ganhar
	// amostras sem dominar nem ser esfomeada. fastest=0 = comportamento classico.
	{
		uint32_t tms = cs->option.server.fastest;
		for(i=0; i<nbsrv-1; i++)
			for(j=i+1; j<nbsrv; j++) {
				int sw;
				if (tms) {
					uint32_t ti = psrvlist[i]->ecmtime ? (psrvlist[i]->ecmtime/tms) : 1;
					uint32_t tj = psrvlist[j]->ecmtime ? (psrvlist[j]->ecmtime/tms) : 1;
					sw = ( (ti > tj) || ((ti==tj) && (psrvlist[i]->srv->lastecmtime > psrvlist[j]->srv->lastecmtime)) );
				} else {
					sw = ( psrvlist[i]->srv->lastecmtime > psrvlist[j]->srv->lastecmtime );
				}
				if (sw) {
					srvtemp = psrvlist[i];
					psrvlist[i] = psrvlist[j];
					psrvlist[j] = srvtemp;
				}
			}
	}

	ticks=GetTickCount();
	for(i=0; i<nbsrv; i++)
		psrvlist[i]->ecmperhr = (psrvlist[i]->srv->ecmnb*3600*1000) / ( 1+ (ticks-psrvlist[i]->srv->connection.time)+psrvlist[i]->srv->connection.uptime );

	// HEALTH SCORING: pontua cada server e remove os doentes (dropoff)
	if (cs->option.health.enable) {
		for(i=0; i<nbsrv; i++) {
			psrvlist[i]->health = srv_healthscore(cs, psrvlist[i]->srv);
			mlogf(LOGDEBUG,getdbgflagpro(DBG_SERVER,0,psrvlist[i]->srv->id,cs->id)," health: server (%s:%d) score=%d (ok=%d/%d tmo=%d baddcw=%d cwbad=%d)\n",
				psrvlist[i]->srv->host->name, psrvlist[i]->srv->port, psrvlist[i]->health,
				psrvlist[i]->srv->ecmok, psrvlist[i]->srv->ecmnb, psrvlist[i]->srv->ecmtimeout, psrvlist[i]->srv->ecmerrdcw, psrvlist[i]->srv->cwbad);
		}

		if (cs->option.health.dropoff>0) {
			int havegood = 0;
			for(j=0; j<nbsrv; j++)
				if (psrvlist[j]->health >= cs->option.health.dropoff) { havegood = 1; break; }
			if (havegood) {
				i=0;
				for(j=0; j<nbsrv; j++) {
					// FIX v1.26: servers SEM amostras (ecmnb < minecms) sao
					// "desconhecidos", nao "doentes" - participam para poderem
					// ganhar historial (antes: reader novo com health=0 era
					// excluido para sempre enquanto existisse um veterano bom)
					if ( (psrvlist[j]->health >= cs->option.health.dropoff) ||
					     (psrvlist[j]->srv->ecmnb < cs->option.health.minecms) ) {
						if (i<j) psrvlist[i] = psrvlist[j];
						i++;
					}
					else mlogf(LOGDEBUG,getdbgflagpro(DBG_SERVER,0,psrvlist[j]->srv->id,cs->id)," [!] server (%s:%d) health=%d abaixo de dropoff=%d, fora deste pedido\n",
						psrvlist[j]->srv->host->name, psrvlist[j]->srv->port, psrvlist[j]->health, cs->option.health.dropoff);
				}
				psrvlist[i] = NULL;
				nbsrv = i;
			}
		}
	}

	if (!bestone)

		// Arrange by ECM LAST SENT TIME && unbusy state & sid ok
		for(i=0; i<nbsrv-1; i++)
		for(j=i+1; j<nbsrv; j++) {

				if ( (psrvlist[i]->val>=0)&&(psrvlist[i]->srv->priority > psrvlist[j]->srv->priority) ) continue;
				if ( (psrvlist[j]->val>=0)&&(psrvlist[j]->srv->priority > psrvlist[i]->srv->priority) ) { // check if using local card
					srvtemp = psrvlist[i];
					psrvlist[i] = psrvlist[j];
					psrvlist[j] = srvtemp;
				}
				else if (psrvlist[i]->val>=0) {
					if (psrvlist[j]->val>=0) {
						// Check for card uphops
						if (psrvlist[i]->uphops > psrvlist[j]->uphops) {
							srvtemp = psrvlist[i];
							psrvlist[i] = psrvlist[j];
							psrvlist[j] = srvtemp;
						}
						else if ( psrvlist[i]->prorank > psrvlist[j]->prorank ) {
							srvtemp = psrvlist[i];
							psrvlist[i] = psrvlist[j];
							psrvlist[j] = srvtemp;
						}
						else if ( hop_better(psrvlist[i], psrvlist[j]) ) {
							srvtemp = psrvlist[i];
							psrvlist[i] = psrvlist[j];
							psrvlist[j] = srvtemp;
						}
						else if ( health_better(psrvlist[i], psrvlist[j]) ) {
							srvtemp = psrvlist[i];
							psrvlist[i] = psrvlist[j];
							psrvlist[j] = srvtemp;
						}
						else if  ( psrvlist[i]->ecmperhr > psrvlist[j]->ecmperhr ) {
							srvtemp = psrvlist[i];
							psrvlist[i] = psrvlist[j];
							psrvlist[j] = srvtemp;
						}
					}
				}
				else if (psrvlist[i]->val==-1) {
					if (psrvlist[j]->val>=0) {
						srvtemp = psrvlist[i];
						psrvlist[i] = psrvlist[j];
						psrvlist[j] = srvtemp;
					}
					else if (psrvlist[j]->val==-1) {
						if ( psrvlist[i]->prorank > psrvlist[j]->prorank ) {
							srvtemp = psrvlist[i];
							psrvlist[i] = psrvlist[j];
							psrvlist[j] = srvtemp;
						}
						else if ( hop_better(psrvlist[i], psrvlist[j]) ) {
							srvtemp = psrvlist[i];
							psrvlist[i] = psrvlist[j];
							psrvlist[j] = srvtemp;
						}
						else if ( health_better(psrvlist[i], psrvlist[j]) ) {
							srvtemp = psrvlist[i];
							psrvlist[i] = psrvlist[j];
							psrvlist[j] = srvtemp;
						}
						else if  ( psrvlist[i]->ecmperhr > psrvlist[j]->ecmperhr ) {
							srvtemp = psrvlist[i];
							psrvlist[i] = psrvlist[j];
							psrvlist[j] = srvtemp;
						}
					}
				}
				else {
					if (psrvlist[j]->val>=-1) {
						srvtemp = psrvlist[i];
						psrvlist[i] = psrvlist[j];
						psrvlist[j] = srvtemp;
					}
					else {
						if ( psrvlist[i]->prorank > psrvlist[j]->prorank ) {
							srvtemp = psrvlist[i];
							psrvlist[i] = psrvlist[j];
							psrvlist[j] = srvtemp;
						}
						else if ( hop_better(psrvlist[i], psrvlist[j]) ) {
							srvtemp = psrvlist[i];
							psrvlist[i] = psrvlist[j];
							psrvlist[j] = srvtemp;
						}
						else if ( health_better(psrvlist[i], psrvlist[j]) ) {
							srvtemp = psrvlist[i];
							psrvlist[i] = psrvlist[j];
							psrvlist[j] = srvtemp;
						}
						else if  ( psrvlist[i]->ecmperhr > psrvlist[j]->ecmperhr ) {
							srvtemp = psrvlist[i];
							psrvlist[i] = psrvlist[j];
							psrvlist[j] = srvtemp;
						}
					}
				}
		}

	else

		for(i=0; i<nbsrv-1; i++)
		for(j=i+1; j<nbsrv; j++) {

				if ( (psrvlist[i]->val>0)&&(psrvlist[i]->srv->priority > psrvlist[j]->srv->priority) ) continue;

				if (psrvlist[i]->val>0) {
					if ( psrvlist[j]->srv->priority > psrvlist[i]->srv->priority ) {
						srvtemp = psrvlist[i];
						psrvlist[i] = psrvlist[j];
						psrvlist[j] = srvtemp;
					}
					else if (psrvlist[j]->val>0) {
						if ( psrvlist[i]->prorank > psrvlist[j]->prorank ) {
							srvtemp = psrvlist[i];
							psrvlist[i] = psrvlist[j];
							psrvlist[j] = srvtemp;
						}
						else if ( hop_better(psrvlist[i], psrvlist[j]) ) {
							srvtemp = psrvlist[i];
							psrvlist[i] = psrvlist[j];
							psrvlist[j] = srvtemp;
						}
						else if ( health_better(psrvlist[i], psrvlist[j]) ) {
							srvtemp = psrvlist[i];
							psrvlist[i] = psrvlist[j];
							psrvlist[j] = srvtemp;
						}
						else if  ( ( psrvlist[i]->ecmperhr > psrvlist[j]->ecmperhr ) ) {
							srvtemp = psrvlist[i];
							psrvlist[i] = psrvlist[j];
							psrvlist[j] = srvtemp;
						}
					}
				}
				else if (psrvlist[i]->val==0) {
					if (psrvlist[j]->val>0) {
						srvtemp = psrvlist[i];
						psrvlist[i] = psrvlist[j];
						psrvlist[j] = srvtemp;
					}
					else if (psrvlist[j]->val==0) {
						if ( psrvlist[i]->prorank > psrvlist[j]->prorank ) {
							srvtemp = psrvlist[i];
							psrvlist[i] = psrvlist[j];
							psrvlist[j] = srvtemp;
						}
						else if ( hop_better(psrvlist[i], psrvlist[j]) ) {
							srvtemp = psrvlist[i];
							psrvlist[i] = psrvlist[j];
							psrvlist[j] = srvtemp;
						}
						else if ( health_better(psrvlist[i], psrvlist[j]) ) {
							srvtemp = psrvlist[i];
							psrvlist[i] = psrvlist[j];
							psrvlist[j] = srvtemp;
						}
						else if  ( ( psrvlist[i]->ecmperhr > psrvlist[j]->ecmperhr ) ) {
							srvtemp = psrvlist[i];
							psrvlist[i] = psrvlist[j];
							psrvlist[j] = srvtemp;
						}
					}
				}
				else {
					if (psrvlist[j]->val>=0) {
						srvtemp = psrvlist[i];
						psrvlist[i] = psrvlist[j];
						psrvlist[j] = srvtemp;
					}
					else {
						if  ( psrvlist[i]->val < psrvlist[j]->val ) {
							srvtemp = psrvlist[i];
							psrvlist[i] = psrvlist[j];
							psrvlist[j] = srvtemp;
						}
					}
				}
		}

	return nbsrv;

}


