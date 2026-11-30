///////////////////////////////////////////////////////////////////////////////
// SETDCW
///////////////////////////////////////////////////////////////////////////////

inline void peer_hitprofile( struct cachepeer_data *peer, int csid )
{
	int i;
	for(i=0; i<MAX_CSPORTS; i++) {
		if (!peer->csporthit[i].csid) {
			peer->csporthit[i].csid = csid;
			peer->csporthit[i].hits = 1;
			break;
		}
		else if (peer->csporthit[i].csid==csid) {
			peer->csporthit[i].hits++;
			break;
		}
	}
}

#ifdef CACHEEX
inline void cacheex_cccam_hitprofile( struct cc_client_data *cli, int csid )
{
	int i;
	for(i=0; i<MAX_CSPORTS; i++) {
		if (!cli->csporthit[i].csid) {
			cli->csporthit[i].csid = csid;
			cli->csporthit[i].hits = 1;
			break;
		}
		else if (cli->csporthit[i].csid==csid) {
			cli->csporthit[i].hits++;
			break;
		}
	}
}

inline void cacheex_server_hitprofile( struct server_data *srv, int csid )
{
	int i;
	for(i=0; i<MAX_CSPORTS; i++) {
		if (!srv->csporthit[i].csid) {
			srv->csporthit[i].csid = csid;
			srv->csporthit[i].hits = 1;
			break;
		}
		else if (srv->csporthit[i].csid==csid) {
			srv->csporthit[i].hits++;
			break;
		}
	}
}

#endif


// v1.55 HALFROTATE: historico de CWs por canal (filtro de rotacao CW0/CW1)
// Uma CW legitima partilha sempre UMA meia com o par anterior (a metade
// que nao rodou) e nunca repete uma meia do mesmo parity apos o carry.
// Fakes de periodo (CWs reais de outros ciclos) falham estes testes.
#define CWHIST_MAX 128
#define CWHIST_RING 8
static struct {
	uint16_t caid; uint32_t provid; uint16_t sid;
	uint32_t srcid; // v1.55.1: cadeia de rotacao POR FONTE (fakes de fonte A nao sujam a B)
	uint8_t cw[CWHIST_RING][16];
	uint8_t n;
	uint32_t last;
} cwhist[CWHIST_MAX];

static int dcw_rotation_ok( uint16_t caid, uint32_t provid, uint16_t sid, uint32_t srcid, uint8_t dcw[16], uint8_t ttl )
{
	uint32_t ticks = GetTickCount();
	int i, freei = -1, oldi = 0, k;
	for (i=0; i<CWHIST_MAX; i++) {
		if ( (cwhist[i].caid==caid) && (cwhist[i].provid==provid) && (cwhist[i].sid==sid) && (cwhist[i].srcid==srcid) ) {
			// canal parado muito tempo (criptoperiodos saltados) -> historico invalido, reiniciar
			if ( (ticks - cwhist[i].last) > 20000 ) {
				memset( &cwhist[i], 0, sizeof(cwhist[i]) );
				cwhist[i].caid = caid; cwhist[i].provid = provid; cwhist[i].sid = sid; cwhist[i].srcid = srcid;
				memcpy( cwhist[i].cw[0], dcw, 16 );
				cwhist[i].n = 1;
				cwhist[i].last = ticks;
				return 1;
			}
			int n = cwhist[i].n;
			// HALFROTATE: tem de partilhar pelo menos uma meia com o par anterior
			if (n>0) {
				int share0 = dcwcmp8( dcw, cwhist[i].cw[n-1] );
				int share1 = dcwcmp8( dcw+8, cwhist[i].cw[n-1]+8 );
				if (!share0 && !share1) {
					mlogf(LOGWARNING,0," hrot: sem meia em comum ch %04x:%06x:%04x srv %04x (fake de periodo?)\n", caid, provid, sid, srcid);
					return 0;
				}
				// HALFREPEAT: meia igual a uma de pares anteriores (alem do carry)
				int lim = (ttl>1)?ttl:2;
				if (lim > (n-1)) lim = n-1;
				for (k=1; k<=lim; k++) {
					if (n-1-k < 0) break;
					if ( dcwcmp8( dcw, cwhist[i].cw[n-1-k] ) ) {
						mlogf(LOGWARNING,0," hrot: CW0 repetida ch %04x:%06x:%04x srv %04x (fake de periodo?)\n", caid, provid, sid, srcid);
						return 0;
					}
					if ( dcwcmp8( dcw+8, cwhist[i].cw[n-1-k]+8 ) ) {
						mlogf(LOGWARNING,0," hrot: CW1 repetida ch %04x:%06x:%04x srv %04x (fake de periodo?)\n", caid, provid, sid, srcid);
						return 0;
					}
				}
			}
			// aceitar e registar
			if (n>=CWHIST_RING) {
				for (k=0; k<CWHIST_RING-1; k++) memcpy( cwhist[i].cw[k], cwhist[i].cw[k+1], 16 );
				memcpy( cwhist[i].cw[CWHIST_RING-1], dcw, 16 );
			}
			else {
				memcpy( cwhist[i].cw[n], dcw, 16 );
				cwhist[i].n = n+1;
			}
			cwhist[i].last = ticks;
			return 1;
		}
		if (!cwhist[i].caid && (freei<0)) freei = i;
		if (cwhist[i].last < cwhist[oldi].last) oldi = i;
	}
	i = (freei>=0) ? freei : oldi;
	memset( &cwhist[i], 0, sizeof(cwhist[i]) );
	cwhist[i].caid = caid; cwhist[i].provid = provid; cwhist[i].sid = sid; cwhist[i].srcid = srcid;
	memcpy( cwhist[i].cw[0], dcw, 16 );
	cwhist[i].n = 1;
	cwhist[i].last = ticks;
	return 1;
}


// v1.63.3/v1.63.4 PARITY FILTER (NOS 1802): a metade fresca do par tem de bater
// com o byte0 do ECM. Regra extraida dos 1785 pares clean do arquivo
// (linha clean, 10-13 Out): byte0=80 -> metade1 persiste/metade0 muda (670/670),
// byte0=81 -> metade0 persiste/metade1 muda (671/671).
// v1.63.4: DESACTIVADO em producao - as fontes actuais servem a metade errada
// com frequencia (lag de 1 periodo) e rejeitar esfomeia a box (34% entregas).
// A regra e valida (o cartao clean nunca falha) - reactivar quando houver
// uma fonte limpa como referencia.
#if 0
#define PARITY_MAX 64
static struct {
	uint16_t caid; uint32_t provid; uint16_t sid;
	uint32_t hash;
	uint8_t cw[16];
	uint32_t t;
} parity_tab[PARITY_MAX];

static int dcw_parity_ok( ECM_DATA *ecm, uint8_t dcw[16] )
{
	if (ecm->caid != 0x1802) return 1; // so NOS por agora (MEO tem SWAP proprio)
	if (!ecm->ecmlen) return 1;
	uint8_t b0 = ecm->ecm[0];
	if (b0 != 0x80 && b0 != 0x81) return 1;
	uint32_t ticks = GetTickCount();
	int i, freei = -1, oldi = 0;
	for (i=0; i<PARITY_MAX; i++) {
		if ( parity_tab[i].caid==ecm->caid && parity_tab[i].provid==ecm->provid && parity_tab[i].sid==ecm->sid ) break;
		if (!parity_tab[i].caid && freei<0) freei = i;
		if (parity_tab[i].t < parity_tab[oldi].t) oldi = i;
	}
	int isnew = 0;
	if (i>=PARITY_MAX) {
		i = (freei>=0) ? freei : oldi;
		memset(&parity_tab[i], 0, sizeof(parity_tab[i]));
		parity_tab[i].caid = ecm->caid; parity_tab[i].provid = ecm->provid; parity_tab[i].sid = ecm->sid;
		isnew = 1;
	}
	if (isnew || !parity_tab[i].t || (ticks - parity_tab[i].t) > 40000) return 1; // bootstrap/gap
	if (parity_tab[i].hash == ecm->hash) return 1; // 2a fonte do mesmo ECM (consenso)
	if ( dcwcmp16(parity_tab[i].cw, dcw) ) {
		mlogf(LOGINFO,getdbgflag(DBG_CACHE,0,0)," par: par completo repetido (stale) ch %04x:%06x:%04x - a espera de outra fonte\n",
			ecm->caid, ecm->provid, ecm->sid);
		return 0;
	}
	uint8_t *prev = parity_tab[i].cw;
	int ok;
	if (b0 == 0x80) ok = dcwcmp8(dcw+8, prev+8) && !dcwcmp8(dcw, prev);
	else            ok = dcwcmp8(dcw, prev) && !dcwcmp8(dcw+8, prev+8);
	if (!ok) {
		mlogf(LOGINFO,getdbgflag(DBG_CACHE,0,0)," par: metade fresca errada (ecm %02x) ch %04x:%06x:%04x - a espera de outra fonte\n",
			b0, ecm->caid, ecm->provid, ecm->sid);
	}
	return ok;
}

static void dcw_parity_note( ECM_DATA *ecm, uint8_t dcw[16] )
{
	if (ecm->caid != 0x1802) return;
	if (!ecm->ecmlen) return;
	uint8_t b0 = ecm->ecm[0];
	if (b0 != 0x80 && b0 != 0x81) return;
	uint32_t ticks = GetTickCount();
	int i, freei = -1, oldi = 0;
	for (i=0; i<PARITY_MAX; i++) {
		if ( parity_tab[i].caid==ecm->caid && parity_tab[i].provid==ecm->provid && parity_tab[i].sid==ecm->sid ) break;
		if (!parity_tab[i].caid && freei<0) freei = i;
		if (parity_tab[i].t < parity_tab[oldi].t) oldi = i;
	}
	if (i>=PARITY_MAX) {
		i = (freei>=0) ? freei : oldi;
		memset(&parity_tab[i], 0, sizeof(parity_tab[i]));
		parity_tab[i].caid = ecm->caid; parity_tab[i].provid = ecm->provid; parity_tab[i].sid = ecm->sid;
	}
	memcpy(parity_tab[i].cw, dcw, 16);
	parity_tab[i].hash = ecm->hash;
	parity_tab[i].t = ticks;
}
#endif


inline int dcwcheck_nds( ECM_DATA *ecm, uint8_t dcw[16], int swap )
{
	char nullcw[8] = "\0\0\0\0\0\0\0\0";
	//Must be halfnulled dcw
	//if ( memcmp(dcw,nullcw,3) && memcmp(dcw+8,nullcw,3) ) return 0;
	// get cwcycle
	int cwcycle = 0;
	if ( dcwcmp8(dcw,nullcw) ) cwcycle = 1;
	else if ( dcwcmp8(dcw+8,nullcw) ) cwcycle = 0;
	//
	//if (ecm->cw1cycle==0) return 1;
	if (0x81==ecm->ecm[0]) {
		if (cwcycle==1) return 1;
#ifdef DCWSWAP
		else if (swap) {
			char tmp[8];
			memcpy( tmp, dcw, 8);
			memcpy( dcw, dcw+8, 8);
			memcpy( dcw+8, tmp, 8);
			return 1;
		}
#endif
		else return 0;
	}
	else {
		if (cwcycle==0) return 1;
#ifdef DCWSWAP
		else if (swap) {
			char tmp[8];
			memcpy( tmp, dcw, 8);
			memcpy( dcw, dcw+8, 8);
			memcpy( dcw+8, tmp, 8);
			return 1;
		}
#endif
		else return 0;
	}
}


// v1.46 B8: idents maus por CAID (aprendido pelo motor)
// - cada anomalia do motor conta para o (caid,provid) da fonte
// - >=5 anomalias em 10min marca o ident por 1h (filtro automatico)
#define BADIDENT_MAX 16
static struct {
	uint16_t caid;
	uint32_t provid;
	uint32_t cnt;
	uint32_t t0;
	uint32_t marked;
} badident[BADIDENT_MAX];

static void badident_note(uint16_t caid, uint32_t provid)
{
	uint32_t ticks = GetTickCount();
	int i, free = -1;
	for (i=0; i<BADIDENT_MAX; i++) {
		if (badident[i].caid==caid && badident[i].provid==provid) break;
		if (free<0 && !badident[i].caid) free = i;
	}
	if (i==BADIDENT_MAX) {
		if (free<0) return;
		i = free;
		badident[i].caid = caid;
		badident[i].provid = provid;
		badident[i].cnt = 0;
		badident[i].t0 = ticks;
		badident[i].marked = 0;
	}
	if ( (uint32_t)(ticks - badident[i].t0) > 600000 ) {
		badident[i].t0 = ticks;
		badident[i].cnt = 0;
	}
	badident[i].cnt++;
	if (badident[i].cnt >= 5 && !badident[i].marked) {
		badident[i].marked = ticks;
		mlogf(LOGINFO,getdbgflag(DBG_CACHE,0,0)," ident: %04x:%06x marcado como mau (5 anomalias em 10min)\n", caid, provid);
	}
}

int dcwchan_badident_check(uint16_t caid, uint32_t provid)
{
	uint32_t ticks = GetTickCount();
	int i;
	for (i=0; i<BADIDENT_MAX; i++) {
		if (badident[i].caid!=caid || badident[i].provid!=provid) continue;
		if (badident[i].marked && ((uint32_t)(ticks - badident[i].marked) < 3600000)) return 1;
		return 0;
	}
	return 0;
}

// v1.48 DEADCHAN: canais mortos (pedidos mas sem resposta ha X min)
// - o motor suprime o storm de pedidos aos readers (protege o cartao/failban)
// - de RETRY em RETRY segundos deixa passar 1 probe para detetar recuperacao
#define DEADCHAN_MAX 64
static struct {
	uint16_t caid;
	uint32_t provid;
	uint16_t sid;
	uint32_t lastans;  // ultima resposta boa (0 = nunca)
	uint32_t firstreq; // 1o pedido sem resposta (inicio da janela de tolerancia)
	uint32_t lastreq;  // ultimo pedido
	uint32_t mark;     // inicio da janela de supressao (0 = canal vivo)
} deadchan[DEADCHAN_MAX];

void deadchan_answer(uint16_t caid, uint32_t provid, uint16_t sid)
{
	uint32_t ticks = GetTickCount();
	int i, free = -1, old = 0;
	for (i=0; i<DEADCHAN_MAX; i++) {
		if (deadchan[i].caid==caid && deadchan[i].provid==provid && deadchan[i].sid==sid) {
			deadchan[i].lastans = ticks;
			deadchan[i].lastreq = ticks;
			deadchan[i].firstreq = 0;
			deadchan[i].mark = 0;
			return;
		}
		if (!deadchan[i].caid && free<0) free = i;
		if (deadchan[i].lastreq < deadchan[old].lastreq) old = i;
	}
	i = (free>=0) ? free : old;
	memset( &deadchan[i], 0, sizeof(deadchan[i]) );
	deadchan[i].caid = caid;
	deadchan[i].provid = provid;
	deadchan[i].sid = sid;
	deadchan[i].lastans = ticks;
	deadchan[i].lastreq = ticks;
}

// 1 = canal morto: nao pedir aos readers agora (janela de supressao activa)
int deadchan_suppress(uint16_t caid, uint32_t provid, uint16_t sid, struct cardserver_data *cs)
{
	if (!cs || !cs->option.dcw.deadchan) return 0;
	uint32_t ticks = GetTickCount();
	uint32_t mintime = cs->option.dcw.deadchan_mintime * 60000;
	uint32_t retry = cs->option.dcw.deadchan_retry * 1000;
	int i, free = -1, old = 0;
	for (i=0; i<DEADCHAN_MAX; i++) {
		if (deadchan[i].caid==caid && deadchan[i].provid==provid && deadchan[i].sid==sid) break;
		if (!deadchan[i].caid && free<0) free = i;
		if (deadchan[i].lastreq < deadchan[old].lastreq) old = i;
	}
	if (i==DEADCHAN_MAX) {
		i = (free>=0) ? free : old;
		memset( &deadchan[i], 0, sizeof(deadchan[i]) );
		deadchan[i].caid = caid;
		deadchan[i].provid = provid;
		deadchan[i].sid = sid;
	}
	deadchan[i].lastreq = ticks;
	if (deadchan[i].lastans && ((uint32_t)(ticks - deadchan[i].lastans) < mintime)) return 0; // vivo
	if (!deadchan[i].firstreq) { deadchan[i].firstreq = ticks; return 0; } // 1o pedido sem resposta: deixa passar, comeca a contar
	if ((uint32_t)(ticks - deadchan[i].firstreq) < mintime) return 0; // dentro da tolerancia: pergunta normalmente
	if (deadchan[i].mark && ((uint32_t)(ticks - deadchan[i].mark) < retry)) return 1; // janela: suprime
	// janela expirou (ou 1a vez): deixa passar ESTE pedido (probe) e re-marca
	deadchan[i].mark = ticks;
	if (deadchan[i].lastans) {
		mlogf(LOGINFO,getdbgflag(DBG_CACHE,0,0)," deadchan: ch %04x:%06x:%04x sem resposta ha %ds - a suprimir storm (probe de %us em %us)\n",
			caid, provid, sid, (int)((ticks-deadchan[i].lastans)/1000), retry/1000, retry/1000);
	}
	else {
		mlogf(LOGINFO,getdbgflag(DBG_CACHE,0,0)," deadchan: ch %04x:%06x:%04x sem resposta ha %dm - a suprimir storm\n",
			caid, provid, sid, (int)((ticks-deadchan[i].firstreq)/60000));
	}
	prot_event_add("DEADCHAN: ch %04x:%06x:%04x sem resposta - storm suprimido", caid, provid, sid);
	return 0; // probe: este pedido passa; os seguintes ficam suprimidos na janela
}

// top de canais mortos (para a GUI) - por tempo desde a ultima resposta
int deadchan_top(int max, uint16_t *caid, uint32_t *provid, uint16_t *sid, uint32_t *age)
{
	uint32_t ticks = GetTickCount();
	int idx[DEADCHAN_MAX];
	int n = 0, i, j;
	for (i=0; i<DEADCHAN_MAX; i++) {
		if (!deadchan[i].caid) continue;
		if (deadchan[i].lastans) {
			uint32_t a = (uint32_t)(ticks - deadchan[i].lastans);
			if (a < 60000) continue; // so mortos (>1min sem resposta)
		}
		idx[n++] = i;
	}
	for (i=0; i<n-1; i++) {
		for (j=i+1; j<n; j++) {
			uint32_t ai = deadchan[idx[i]].lastans ? (ticks-deadchan[idx[i]].lastans) : 0xFFFFFFFF;
			uint32_t aj = deadchan[idx[j]].lastans ? (ticks-deadchan[idx[j]].lastans) : 0xFFFFFFFF;
			if (aj > ai) { int t = idx[i]; idx[i] = idx[j]; idx[j] = t; }
		}
	}
	if (n>max) n = max;
	for (i=0; i<n; i++) {
		caid[i] = deadchan[idx[i]].caid;
		provid[i] = deadchan[idx[i]].provid;
		sid[i] = deadchan[idx[i]].sid;
		age[i] = deadchan[idx[i]].lastans ? (ticks-deadchan[idx[i]].lastans)/1000 : 0xFFFFFFFF;
	}
	return n;
}

// v1.48 VERDICT: feedback real da box (abriu/nao abriu) sobre as CWs servidas
// - a box reporta via HTTP /verdict; a CW ma marca a fonte que a serviu
#define VERDICT_MAX 128
static struct {
	uint16_t caid;
	uint32_t provid;
	uint16_t sid;
	uint8_t cw[16];
	uint32_t t;
	int srcid;
	int srctype;
	uint8_t reported;
} verdict[VERDICT_MAX];
static int verdict_idx = 0;
static pthread_mutex_t verdict_mutex = PTHREAD_MUTEX_INITIALIZER;

// v1.63 SHEEP DETECTOR: mede a divergencia de CW por fonte (vs a maioria).
// Uma fonte de um saco marcado que sirva a rotacao verdadeira diverge
// consistentemente das outras -> candidata a arbitro automatico.
#define SHEEP_MAX 96
#define SHEEP_WIN_MS 15000
static struct {
	uint16_t caid;
	uint16_t sid;
	uint32_t t;
	uint8_t cw[16];
	int srcid;
} sheep_tab[SHEEP_MAX];
static int sheep_idx = 0;

void sheep_serve(uint16_t caid, uint32_t provid, uint16_t sid, uint8_t *cw, int srctype, int srcid)
{
	if (srctype!=DCW_SOURCE_SERVER) return;
	struct server_data *s = getsrvbyid(srcid&0xffff);
	if (!s) return;
	uint32_t ticks = GetTickCount();
	int i, n = 0, same = 0, diff = 0;
	for (i=0; i<SHEEP_MAX; i++) {
		if (!sheep_tab[i].caid) continue;
		if ((ticks - sheep_tab[i].t) > SHEEP_WIN_MS) continue;
		if (sheep_tab[i].caid!=caid || sheep_tab[i].sid!=sid) continue;
		if (sheep_tab[i].srcid==(srcid&0xffff)) continue; // a propria fonte
		n++;
		if (!memcmp(sheep_tab[i].cw, cw, 16)) same++;
		else diff++;
	}
	if (n) {
		s->sheep_served++;
		if (diff > same) {
			s->sheep_diverged++;
			s->sheep_div_time = ticks;
			// v1.63: anuncia a candidata quando a divergencia e consistente
			// (>=80% das comparacoes, com pelo menos 20 amostras)
			if ( (s->sheep_served>=20) && ((s->sheep_diverged*100)/s->sheep_served >= 80) ) {
				mlogf(LOGINFO,getdbgflag(DBG_SERVER,0,s->id),
					" SHEEP: fonte %d (%s:%d) diverge da maioria em %d/%d (%d%%) - CANDIDATA A ARBITRO (rotacao verdadeira?)\n",
					s->id, s->host?s->host->name:"?", s->port, s->sheep_diverged, s->sheep_served,
					(s->sheep_diverged*100)/s->sheep_served);
			}
		}
	}
	sheep_tab[sheep_idx].caid = caid;
	sheep_tab[sheep_idx].sid = sid;
	sheep_tab[sheep_idx].t = ticks;
	memcpy(sheep_tab[sheep_idx].cw, cw, 16);
	sheep_tab[sheep_idx].srcid = srcid&0xffff;
	sheep_idx = (sheep_idx + 1) % SHEEP_MAX;
}

void verdict_serve(uint16_t caid, uint32_t provid, uint16_t sid, uint8_t *cw, int srctype, int srcid)
{
	pthread_mutex_lock(&verdict_mutex);
	verdict[verdict_idx].caid = caid;
	verdict[verdict_idx].provid = provid;
	verdict[verdict_idx].sid = sid;
	memcpy(verdict[verdict_idx].cw, cw, 16);
	verdict[verdict_idx].t = GetTickCount();
	verdict[verdict_idx].srcid = srcid;
	verdict[verdict_idx].srctype = srctype;
	verdict[verdict_idx].reported = 0;
	verdict_idx = (verdict_idx + 1) % VERDICT_MAX;
	pthread_mutex_unlock(&verdict_mutex);
}

// 1 = CW encontrada e marcada; 0 = nao encontrada (ou ja reportada)
int verdict_report(uint16_t caid, uint32_t provid, uint16_t sid, uint8_t *cw, int ok)
{
	int i, found = 0, srcid = 0, srctype = 0;
	pthread_mutex_lock(&verdict_mutex);
	for (i=0; i<VERDICT_MAX; i++) {
		int s = (verdict_idx - 1 - i + VERDICT_MAX*2) % VERDICT_MAX;
		if (!verdict[s].caid) continue;
		if (memcmp(verdict[s].cw, cw, 16)) continue; // a CW e a chave de match
		if (caid && (verdict[s].caid!=caid)) continue;
		if (verdict[s].reported) break;
		verdict[s].reported = 1;
		found = 1;
		srcid = verdict[s].srcid;
		srctype = verdict[s].srctype;
		break;
	}
	pthread_mutex_unlock(&verdict_mutex);
	if (!found) return 0;
	FILE *fp = fopen("/var/log/multics-verdict.log","a");
	if (fp) {
		time_t t = time(NULL);
		struct tm *lt = localtime(&t);
		fprintf(fp, "%04d/%02d/%02d %02d:%02d:%02d ch %04x:%06x:%04x %s cw %02X%02X%02X%02X%02X%02X%02X%02X %02X%02X%02X%02X%02X%02X%02X%02X src %d srv %d\n",
			lt->tm_year+1900, lt->tm_mon+1, lt->tm_mday, lt->tm_hour, lt->tm_min, lt->tm_sec,
			caid, provid, sid, ok?"OK":"BLACK",
			cw[0],cw[1],cw[2],cw[3],cw[4],cw[5],cw[6],cw[7],
			cw[8],cw[9],cw[10],cw[11],cw[12],cw[13],cw[14],cw[15],
			srctype, (srctype==DCW_SOURCE_SERVER) ? (srcid&0xffff) : 0);
		fclose(fp);
	}
	if (ok) g_verdict_ok++; else g_verdict_black++;
	if (!ok && (srctype==DCW_SOURCE_SERVER)) {
		dcw_badmark( srcid, caid, sid );
		prot_event_add("VERDICT: box reporta CW MA ch %04x:%06x:%04x - fonte %d marcada", caid, provid, sid, srcid&0xffff);
	}
	return 1;
}

// v1.48 GRACE 1802: deteta os periodos de graca da NOS (CW raw com checksums
// validos) vs o pairing CWPK (CW wrapped, checksums aleatorios)
#define GRACE_MAX 64
static struct { uint16_t caid; uint32_t provid; uint16_t sid; uint8_t state; } grace1802[GRACE_MAX];
// state: 0=desconhecido, 1=raw (graca), 2=wrapped (CWPK activo)

static void rawlog_1802_grace(uint16_t caid, uint32_t provid, uint16_t sid, int rawok)
{
	if (caid!=0x1802) return;
	int i, free = -1;
	for (i=0; i<GRACE_MAX; i++) {
		if (grace1802[i].caid==caid && grace1802[i].provid==provid && grace1802[i].sid==sid) break;
		if (free<0 && !grace1802[i].caid) free = i;
	}
	if (i==GRACE_MAX) {
		if (free<0) return;
		i = free;
		grace1802[i].caid = caid;
		grace1802[i].provid = provid;
		grace1802[i].sid = sid;
		grace1802[i].state = 0;
	}
	uint8_t newstate = rawok ? 1 : 2;
	if (grace1802[i].state && (grace1802[i].state != newstate)) {
		if (newstate==1) {
			prot_event_add("GRACE ON: ch %04x:%06x:%04x entrega CW raw (pairing suspenso)", caid, provid, sid);
			mlogf(LOGINFO,getdbgflag(DBG_CACHE,0,0)," grace1802: ch %04x:%06x:%04x GRACE ON (CW raw)\n", caid, provid, sid);
		}
		else {
			prot_event_add("GRACE OFF: ch %04x:%06x:%04x volta ao CWPK (CW wrapped)", caid, provid, sid);
			mlogf(LOGINFO,getdbgflag(DBG_CACHE,0,0)," grace1802: ch %04x:%06x:%04x GRACE OFF (CW wrapped)\n", caid, provid, sid);
		}
	}
	grace1802[i].state = newstate;
}

// v1.48 CWPK ORACULO: anel das CWs 1802 WRAP capturadas (rawlog) para validar
// chaves candidatas (3DES-EDE + checksums de quad) - comando CWPKTEST no telnet
#define CWPK_RING_MAX 256
static uint8_t cwpk_ring[CWPK_RING_MAX][16];
static int cwpk_ring_n = 0;
static int cwpk_ring_i = 0;
static pthread_mutex_t cwpk_mutex = PTHREAD_MUTEX_INITIALIZER;

void cwpk_ring_add(uint8_t *cw)
{
	pthread_mutex_lock(&cwpk_mutex);
	memcpy(cwpk_ring[cwpk_ring_i], cw, 16);
	cwpk_ring_i = (cwpk_ring_i + 1) % CWPK_RING_MAX;
	if (cwpk_ring_n < CWPK_RING_MAX) cwpk_ring_n++;
	pthread_mutex_unlock(&cwpk_mutex);
}

static int cwpk_quad_ok(uint8_t *b, int off)
{
	return ( ((b[off] + b[off+1] + b[off+2]) & 0xFF) == b[off+3] );
}

// 3DES-EDE decrypt de 1 bloco de 8 bytes (D com K1, E com K2, D com K1)
static void cwpk_des3_block(uint8_t *b, byte *k1, byte *k2)
{
	des(k1, DES_IP, b);      // D(K1): IP + rondas em ordem de decifra
	des(k2, DES_RIGHT, b);   // E(K2)
	des(k1, DES_IP_1, b);    // D(K1) + IP^-1
}

// converte uma chave DES de 8 bytes (com paridade no LSB) para o formato
// compacto de 7 bytes usado pelo des() do multics
static void cwpk_des8_to_des7(uint8_t *in8, byte *out7)
{
	int i;
	for (i=0; i<7; i++) out7[i] = (uint8_t)((in8[i] & 0xFE) | (in8[i+1] >> 7));
	out7[7] = 0;
}

// testa uma chave candidata (16 bytes) contra as CWs WRAP capturadas.
// 4 variantes: ordem K1/K2 e K2/K1 x chave 7B direta e 8B com paridade.
void cwpk_test_key(uint8_t *key16, char *out, int outlen)
{
	static uint8_t local[CWPK_RING_MAX][16];
	int n, i, order, layout;
	pthread_mutex_lock(&cwpk_mutex);
	n = cwpk_ring_n;
	for (i=0; i<n; i++)
		memcpy(local[i], cwpk_ring[(cwpk_ring_i - n + i + CWPK_RING_MAX*2) % CWPK_RING_MAX], 16);
	pthread_mutex_unlock(&cwpk_mutex);
	if (!n) {
		snprintf(out, outlen, "CWPKTEST: sem CWs WRAP capturadas (ativar DCW RAWLOG no perfil NOS)\r\n");
		return;
	}
	int pos = 0;
	pos += snprintf(out+pos, outlen-pos, "CWPKTEST: %d CWs WRAP no anel\r\n", n);
	for (order=0; order<2; order++) {
		for (layout=0; layout<2; layout++) {
			byte k1[8], k2[8];
			uint8_t *a = order ? key16+8 : key16;
			uint8_t *b = order ? key16   : key16+8;
			if (layout==0) {
				memcpy(k1, a, 7); k1[7] = 0;
				memcpy(k2, b, 7); k2[7] = 0;
			}
			else {
				cwpk_des8_to_des7(a, k1);
				cwpk_des8_to_des7(b, k2);
			}
			int full = 0, quad = 0;
			for (i=0; i<n; i++) {
				uint8_t h0[8], h1[8];
				memcpy(h0, local[i], 8);
				memcpy(h1, local[i]+8, 8);
				cwpk_des3_block(h0, k1, k2);
				cwpk_des3_block(h1, k1, k2);
				int q = (cwpk_quad_ok(h0,0)?1:0) + (cwpk_quad_ok(h0,4)?1:0)
				      + (cwpk_quad_ok(h1,0)?1:0) + (cwpk_quad_ok(h1,4)?1:0);
				quad += q;
				if (q==4) full++;
			}
			pos += snprintf(out+pos, outlen-pos, "  %s/%s: full=%d/%d (%d%%) quads=%d/%d\r\n",
				order?"K2K1":"K1K2", layout?"8B-paridade":"7B-direto",
				full, n, n?(full*100)/n:0, quad, n*4);
		}
	}
	pos += snprintf(out+pos, outlen-pos, "  (chave certa => ~100%% full numa das variantes)\r\n");
}

// Per-channel DCW state: CYCLE ENGINE v1.40 (motor unico de ciclo)
struct dcwchan_data {
	struct dcwchan_data *next;
	uint16_t caid;
	uint32_t provid;
	uint16_t sid;
	uint8_t cw[16];
	uint8_t cw2[16]; // CW anterior (janela de 2 para LASTCWONNOK)
	uint32_t lasthash; // hash da ultima CW aceite
	uint32_t lasttime; // tempo da ultima CW aceite
	uint8_t lasthalf; // 0 = metade0 mudou por ultimo, 1 = metade1, 2 = ambas/desconhecido
	uint32_t cad_ema; // EMA da cadencia em ms (16.16 fixed point)
	uint8_t samples;  // nr de mudancas aprendidas
	uint32_t anomalies; // total de anomalias (para a GUI)
	uint8_t stale_cnt; // v1.44: stales recentes (janela de 60s) - gate do stale-hold
	uint32_t stale_t0; // v1.44: inicio da janela de stales
};

static struct dcwchan_data *dcwchan_list = NULL;
static pthread_mutex_t dcwchan_mutex = PTHREAD_MUTEX_INITIALIZER;

// CYCLE ENGINE v1.40: um unico motor de ciclo por canal.
// Retorno: 0 = ok, 1 = STALE (par completo repetido com hash novo),
//          2 = violacao do padrao (metade repetida / par completo quando alternava),
//          3 = mudanca demasiado rapida.
// A janela (cw/cw2) e SEMPRE actualizada (alimenta o LASTCWONNOK);
// o caller decide a accao das anomalias conforme a opcao do perfil.
int dcwchan_engine(ECM_DATA *ecm, uint8_t dcw[16])
{
	char nullcw[8] = "\0\0\0\0\0\0\0\0";
	uint32_t now = GetTickCount();
	int ret = 0;

	pthread_mutex_lock(&dcwchan_mutex);
	struct dcwchan_data *e = dcwchan_list;
	while (e) {
		if (e->caid==ecm->caid && e->provid==ecm->provid && e->sid==ecm->sid) break;
		e = e->next;
	}
	if (!e) {
		e = malloc(sizeof(struct dcwchan_data));
		memset(e, 0, sizeof(struct dcwchan_data));
		e->caid = ecm->caid;
		e->provid = ecm->provid;
		e->sid = ecm->sid;
		memcpy(e->cw, dcw, 16);
		e->lasthash = ecm->hash;
		e->lasttime = now;
		e->lasthalf = 2;
		e->next = dcwchan_list;
		dcwchan_list = e;
		pthread_mutex_unlock(&dcwchan_mutex);
		return 0;
	}

	int r0 = memcmp(e->cw, dcw, 8)!=0;
	int r1 = memcmp(e->cw+8, dcw+8, 8)!=0;
	uint32_t delta = now - e->lasttime;

	if (!r0 && !r1) {
		// par completo repetido
		if (e->lasthash && (e->lasthash != ecm->hash)) {
			e->anomalies++;
			mlogf(LOGINFO,getdbgflag(DBG_CACHE,0,0)," cyc: STALE (par repetido, hash novo) ch %04x:%06x:%04x cad~%ums\n",
				ecm->caid, ecm->provid, ecm->sid, e->cad_ema>>16);
			ret = 1;
			// v1.44: janela de stales (60s) - o hold so actua com stales persistentes
			if ( (uint32_t)(now - e->stale_t0) > 60000 ) { e->stale_cnt = 0; e->stale_t0 = now; }
			if (e->stale_cnt < 255) e->stale_cnt++;
		}
	}
	else if (r0 && r1) {
		// ambas as metades mudaram: anomalia apenas se a fonte alternava antes
		if (e->samples >= 6 && (e->lasthalf==0 || e->lasthalf==1)) {
			e->anomalies++;
			mlogf(LOGINFO,getdbgflag(DBG_CACHE,0,0)," cyc: par completo novo (fonte nao alterna) ch %04x:%06x:%04x cad~%ums\n",
				ecm->caid, ecm->provid, ecm->sid, e->cad_ema>>16);
			ret = 2;
		}
		e->lasthalf = 2;
	}
	else {
		// uma metade mudou (half-null: a metade preenchida conta)
		int half = r0 ? 0 : 1;
		if ( dcwcmp8(dcw,nullcw) || dcwcmp8(dcw+8,nullcw) ) half = dcwcmp8(dcw,nullcw) ? 0 : 1;
		if (e->samples >= 6 && e->lasthalf==half) {
			e->anomalies++;
			mlogf(LOGINFO,getdbgflag(DBG_CACHE,0,0)," cyc: metade %d repetida (violacao de alternancia) ch %04x:%06x:%04x\n",
				half, ecm->caid, ecm->provid, ecm->sid);
			ret = 2;
		}
		e->lasthalf = half;
	}

	// guarda de velocidade minima
	if (delta && delta < 3000) {
		e->anomalies++;
		mlogf(LOGINFO,getdbgflag(DBG_CACHE,0,0)," cyc: mudanca demasiado rapida (%ums) ch %04x:%06x:%04x\n",
			delta, ecm->caid, ecm->provid, ecm->sid);
		if (!ret) ret = 3;
	}

	// aprendizagem da cadencia (EMA 16.16)
	if (delta >= 3000) {
		// v1.44: clamp da amostra ao periodo real por familia de CAID.
		// A malha estica as cadencia para 20-45s; sem clamp o EMA aprende
		// lixo e o stale-hold/budget actuam fora do ritmo (freezes periodicos).
		uint32_t d = delta;
		if ( (ecm->caid>>8)==0x18 ) { // MEO/NOS 30W: periodo real 15s, alternancia 7.5s
			if (d < 11000) d = 7500;
			else d = 15000;
		}
		else if (d > 45000) d = 45000; // outras familias: nao deixar esticar sem limite
		uint32_t cad = d<<16;
		if (!e->cad_ema) e->cad_ema = cad;
		else e->cad_ema = ((e->cad_ema>>2)*3) + (cad>>2); // EMA ~0.25
		if (e->samples < 255) e->samples++;
	}

	// janela (alimenta o LASTCWONNOK)
	// v1.52 FIX: so o STALE (ret==1) conta como ident mau, e nunca o
	// wildcard 000000 (banir o wildcard = blackscreen de TODO o operador).
	// ret==2 (metade repetida / par completo) e ret==3 (mudanca rapida)
	// sao comportamento NORMAL dos canais paired (CWPK): meia CW por ECM.
	if (ret==1 && ecm->provid) badident_note(ecm->caid, ecm->provid); // v1.46 B8: ident com anomalias
	memcpy(e->cw2, e->cw, 16);
	memcpy(e->cw, dcw, 16);
	e->lasthash = ecm->hash;
	e->lasttime = now;

	pthread_mutex_unlock(&dcwchan_mutex);
	return ret;
}

// cadencia aprendida do canal (ms) - 0 se ainda nao aprendeu
uint32_t dcwchan_getcadence(uint16_t caid, uint32_t provid, uint16_t sid)
{
	uint32_t cad = 0;
	pthread_mutex_lock(&dcwchan_mutex);
	struct dcwchan_data *e = dcwchan_list;
	while (e) {
		if (e->caid==caid && e->provid==provid && e->sid==sid) {
			cad = e->cad_ema>>16;
			break;
		}
		e = e->next;
	}
	pthread_mutex_unlock(&dcwchan_mutex);
	return cad;
}

// v1.44: gate do stale-hold - so actua com stales persistentes (>=3 em 60s).
// A repeticao legitima de pares do MEO (1-2 stales esporadicos) passa limpa;
// a tempestade de desync (>=3) e que dispara o hold.
int dcwchan_stale_hold(uint16_t caid, uint32_t provid, uint16_t sid)
{
	int hold = 0;
	pthread_mutex_lock(&dcwchan_mutex);
	struct dcwchan_data *e = dcwchan_list;
	while (e) {
		if (e->caid==caid && e->provid==provid && e->sid==sid) {
			hold = (e->stale_cnt >= 3) ? 1 : 0;
			break;
		}
		e = e->next;
	}
	pthread_mutex_unlock(&dcwchan_mutex);
	return hold;
}

// v1.41 pagina Vigia: copia o estado do motor por canal (ordenado por anomalias desc)
int dcwchan_stats(struct dcwchan_info *out, int max)
{
	int n = 0;
	pthread_mutex_lock(&dcwchan_mutex);
	struct dcwchan_data *e = dcwchan_list;
	while (e && n<max) {
		if (e->samples || e->anomalies) {
			out[n].caid = e->caid;
			out[n].provid = e->provid;
			out[n].sid = e->sid;
			out[n].cadence = e->cad_ema>>16;
			out[n].samples = e->samples;
			out[n].anomalies = e->anomalies;
			n++;
		}
		e = e->next;
	}
	pthread_mutex_unlock(&dcwchan_mutex);
	// ordena por anomalias desc (bolha simples, listas pequenas)
	int i, j;
	for (i=0; i<n-1; i++)
		for (j=i+1; j<n; j++)
			if (out[j].anomalies > out[i].anomalies) {
				struct dcwchan_info t = out[i];
				out[i] = out[j];
				out[j] = t;
			}
	return n;
}

// janela de 2 CWs validas do canal - devolve o nr de CWs (1 ou 2)
int dcwchan_getlast2(uint16_t caid, uint32_t provid, uint16_t sid, uint8_t cw1[16], uint8_t cw2[16])
{
	char nullcw[16] = "\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0";
	int found = 0;
	pthread_mutex_lock(&dcwchan_mutex);
	struct dcwchan_data *e = dcwchan_list;
	while (e) {
		if (e->caid==caid && e->provid==provid && e->sid==sid) {
			memcpy(cw1, e->cw, 16);
			if (!dcwcmp16(e->cw2, nullcw) && dcwcmp16(e->cw2, e->cw)) { // cw2 valida e diferente
				memcpy(cw2, e->cw2, 16);
				found = 2;
			}
			else found = 1;
			break;
		}
		e = e->next;
	}
	pthread_mutex_unlock(&dcwchan_mutex);
	return found;
}


// v1.70.19: transformacao de saida do perfil (CAK7 / SWAP) numa funcao unica.
// O DCW AGREE compara a CW ja transformada com as CWs cruas guardadas de cada
// reader; sem aplicar a mesma transformacao a essas copias nunca havia
// consenso e o ECM ficava retido (box sem CW) com CAK7/SWAP activos.
static void dcw_profile_xform(struct cardserver_data *cs, ECM_DATA *ecm, uint8_t dcw[16])
{
	if (cs->option.dcw.cak7) {
		if (cs->option.dcw.cak7inv) dcw_cak7_apply_inv(dcw);
		else dcw_cak7_apply(dcw);
	}
#ifdef DCWSWAP
	if (cs->option.dcw.swap && (ecm->caid==0x1802)) {
		uint8_t tmp[8];
		memcpy(tmp, dcw, 8);
		memcpy(dcw, dcw+8, 8);
		memcpy(dcw+8, tmp, 8);
	}
#endif
}

void ecm_setdcwdata( ECM_DATA *ecm, uint8_t dcw[16], int srctype, int srcid )
{
	char nullcw[16] = "\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0\0";
	if ( dcwcmp16(dcw,nullcw) ) return;

	struct cardserver_data *cs = ecm->cs;
	if (!cs) return;

	if ( dcwcmp8(dcw,nullcw) && dcwcmp8(dcw+8,nullcw) ) return;

	// FILTRO EMBUTIDO (nao configuravel): fake cw com ultimo byte XOR 0xF0
	if ( isfakecw_xorF0(dcw) && !acceptDCW_nanoe0(dcw) ) {
		mlogf(LOGWARNING,0," !!! fake cw detected in setdcw (last byte XOR 0xF0) ch %04x:%06x:%04x\n", ecm->caid, ecm->provid, ecm->sid);
		return;
	}

	// CAK7: transformacao da CW (permutacao + checksum) antes de qualquer validacao
	uint8_t rawcw[16];
	memcpy(rawcw, dcw, 16); // A6: a CW crua antes do CAK7 (para o estudo raw vs transformada)
	// v1.48 RAWLOG: captura pre-transformacao + classificacao raw/wrapped (checksums)
	if (cs->option.dcw.rawlog) {
		int rawok = checksumDCW(rawcw);
		// v1.62 TRUTH: contadores raw/wrap POR FONTE (a coluna Truth na GUI)
		if (srctype==DCW_SOURCE_SERVER) {
			struct server_data *rws = getsrvbyid(srcid&0xffff);
			if (rws) { if (rawok) rws->cws_raw++; else rws->cws_wrap++; }
		}
		rawlog_1802_grace( ecm->caid, ecm->provid, ecm->sid, rawok );
		if (ecm->caid==0x1802 && !rawok) cwpk_ring_add( rawcw ); // CWPK oraculo: guarda as WRAP
		FILE *fp = fopen("/var/log/multics-raw.log","a");
		if (fp) {
			time_t t = time(NULL);
			struct tm *lt = localtime(&t);
			// v1.63 RE: dump do ECM completo (para o estudo dos campos vs CW)
			char ecmhex[512] = "";
			int ei;
			for (ei=0; ei<ecm->ecmlen && ei<150; ei++)
				sprintf(ecmhex+ei*2, "%02X", ecm->ecm[ei]);
			fprintf(fp, "%04d/%02d/%02d %02d:%02d:%02d ch %04x:%06x:%04x %s cw %02X%02X%02X%02X%02X%02X%02X%02X %02X%02X%02X%02X%02X%02X%02X%02X src %d srv %d ecm %s\n",
				lt->tm_year+1900, lt->tm_mon+1, lt->tm_mday, lt->tm_hour, lt->tm_min, lt->tm_sec,
				ecm->caid, ecm->provid, ecm->sid, rawok?"RAW":"WRAP",
				rawcw[0],rawcw[1],rawcw[2],rawcw[3],rawcw[4],rawcw[5],rawcw[6],rawcw[7],
				rawcw[8],rawcw[9],rawcw[10],rawcw[11],rawcw[12],rawcw[13],rawcw[14],rawcw[15],
				srctype, (srctype==DCW_SOURCE_SERVER) ? (srcid&0xffff) : 0, ecmhex);
			fclose(fp);
		}
	}
	// v1.48 CAK7 (inverso: fonte entrega icam) + v1.47.2 SWAP incondicional do par
	// NOS 1802 (a fonte entrega a paridade invertida) - ver dcw_profile_xform()
	dcw_profile_xform(cs, ecm, dcw);

	// DCW LOG: ficheiro de aprendizagem (canal + CW) quando o perfil tem DCW LOG: YES
	if (cs->option.dcw.dcwlog) {
		FILE *fp = fopen("/var/log/multics-cw.log", "a");
		if (fp) {
			time_t t = time(NULL);
			struct tm *lt = localtime(&t);
			if (cs->option.dcw.cak7) {
				fprintf(fp, "%04d/%02d/%02d %02d:%02d:%02d ch %04x:%06x:%04x raw %02X%02X%02X%02X%02X%02X%02X%02X %02X%02X%02X%02X%02X%02X%02X%02X src %d srv %d\n",
					lt->tm_year+1900, lt->tm_mon+1, lt->tm_mday, lt->tm_hour, lt->tm_min, lt->tm_sec,
					ecm->caid, ecm->provid, ecm->sid,
					rawcw[0],rawcw[1],rawcw[2],rawcw[3],rawcw[4],rawcw[5],rawcw[6],rawcw[7],
					rawcw[8],rawcw[9],rawcw[10],rawcw[11],rawcw[12],rawcw[13],rawcw[14],rawcw[15],
					srctype, (srctype==DCW_SOURCE_SERVER) ? (srcid&0xffff) : 0);
			}
			fprintf(fp, "%04d/%02d/%02d %02d:%02d:%02d ch %04x:%06x:%04x cw %02X%02X%02X%02X%02X%02X%02X%02X %02X%02X%02X%02X%02X%02X%02X%02X src %d srv %d\n",
				lt->tm_year+1900, lt->tm_mon+1, lt->tm_mday, lt->tm_hour, lt->tm_min, lt->tm_sec,
				ecm->caid, ecm->provid, ecm->sid,
				dcw[0],dcw[1],dcw[2],dcw[3],dcw[4],dcw[5],dcw[6],dcw[7],
				dcw[8],dcw[9],dcw[10],dcw[11],dcw[12],dcw[13],dcw[14],dcw[15],
				srctype, (srctype==DCW_SOURCE_SERVER) ? (srcid&0xffff) : 0);
			fclose(fp);
		}
	}

	int cwpart = 2;
	if (ecm->cw1cycle) {
		if (ecm->ecm[0]==ecm->cw1cycle) cwpart = 1; else cwpart = 0;
	}
	else {
		if ( dcwcmp8(dcw,nullcw) ) cwpart = 1;
		else if ( dcwcmp8(dcw+8,nullcw) ) cwpart = 0;
	}

	pthread_mutex_lock(&prg.lockecm);

	if (ecm->dcwstatus==STAT_DCW_SUCCESS) {
		pthread_mutex_unlock(&prg.lockecm);
		return;
	}
/*
	if ( !ecmdata_check_cw( ecm->ecm[0], ecm->hash, ecm->caid, ecm->provid, ecm->sid, dcw, cwpart) ) {
		pthread_mutex_unlock(&prg.lockecm);
		return;
	}
*/

	if (srctype!=DCW_SOURCE_CACHE) {
		pthread_mutex_lock( &prg.lockcache );
		int f = cache_check_cw( ecm->recvtime, ecm->ecm[0], ecm->caid, ecm->hash, ecm->sid, ecm->provid, dcw, cwpart);
		pthread_mutex_unlock( &prg.lockcache );
		if (!f) {
			pthread_mutex_unlock(&prg.lockecm);
			return;
		}
	}

	// NAGRA PROTECTION (18xx/19xx): checksum, provider, ciclo e similaridade
	{
		int nochk = 0;
		if (srctype==DCW_SOURCE_SERVER) { struct server_data *ns = getsrvbyid(srcid&0xffff); if (ns && ns->nochecksum) nochk = 1; }
		int ncode = nagra_check( ecm, dcw, nochk );
		if (ncode) {
			// v1.30.1: conta CWs suspeitas por reader (qualidade no load-balance)
			if (srctype==DCW_SOURCE_SERVER) {
				struct server_data *s = getsrvbyid(srcid&0xffff);
				if (s) { s->cwbad++; s->cwbad_time = GetTickCount(); }
			}
			mlogf(LOGINFO,getdbgflag(DBG_CACHE,0,0)," nagra: dcw rejected (code %d) ch %04x:%06x:%04x profile '%s'%s\n",
				ncode, ecm->caid, ecm->provid, ecm->sid, cs->name,
				cs->option.nagra.onbad ? " (drop)" : " (log only)");
			if (cs->option.nagra.onbad) {
				pthread_mutex_unlock(&prg.lockecm);
				return;
			}
		}
	}

	// CWLR (v1.29): CW NAGRA com checksum invalido = lixo -> NAO entregar.
	// Marca a fonte (NOK cache) e deixa o ECM a espera de outra fonte;
	// se nenhuma responder, o timeout cai no LASTCWONNOK (ultima CW boa).
	if (cs->option.nagra.enable && cs->option.nagra.chk
		&& (ecm->caid>=0x1813) && (ecm->caid<=0x1a12)
		&& !checksumDCW(dcw)
		&& !(srctype==DCW_SOURCE_SERVER && getsrvbyid(srcid&0xffff) && getsrvbyid(srcid&0xffff)->nochecksum)) {
		if (srctype==DCW_SOURCE_SERVER) {
			struct server_data *s = getsrvbyid(srcid&0xffff);
			if (s) { srv_nok_record(s, ecm->caid, ecm->sid); srv_bad_record(s, ecm->caid, ecm->sid); s->cwbad++; s->cwbad_time = GetTickCount(); }
		}
		mlogf(LOGINFO,getdbgflagpro(DBG_SERVER,0,0,cs->id)," cwlr: CW lixo (checksum) ch %04x:%06x:%04x src %d - a espera de outra fonte\n",
			ecm->caid, ecm->provid, ecm->sid, srctype);
		pthread_mutex_unlock(&prg.lockecm);
		return;
	}

	// CYCLE ENGINE (v1.40): janela + motor unico de ciclo por canal.
	// A janela e SEMPRE actualizada (alimenta o LASTCWONNOK); as anomalias
	// actuam conforme a opcao DCW CYCLE ENGINE do perfil.
	{
		int anom = dcwchan_engine( ecm, dcw );
		if (anom && cs->option.dcw.cycleengine) {
			if (anom==1 && (srctype==DCW_SOURCE_SERVER)) {
				// v1.44: STALE so segura com stales persistentes (gate 3/60s)
				if (dcwchan_stale_hold(ecm->caid, ecm->provid, ecm->sid)) {
					// segura 1x por fonte e deixa o ECM a espera de outra fonte
					if (!ecm->stalehold) {
						ecm->stalehold = 1;
						struct server_data *s = getsrvbyid(srcid&0xffff);
						if (s) { srv_nok_record(s, ecm->caid, ecm->sid); srv_bad_record(s, ecm->caid, ecm->sid); s->cwbad++; s->cwbad_time = GetTickCount(); }
						mlogf(LOGINFO,getdbgflagpro(DBG_SERVER,0,0,cs->id)," cyc: STALE hold ch %04x:%06x:%04x src %d - a espera de outra fonte\n",
							ecm->caid, ecm->provid, ecm->sid, srctype);
						pthread_mutex_unlock(&prg.lockecm);
						return;
					}
					mlogf(LOGINFO,getdbgflagpro(DBG_SERVER,0,0,cs->id)," cyc: 2a stale da mesma fonte ch %04x:%06x:%04x - entregar\n",
						ecm->caid, ecm->provid, ecm->sid);
				}
				else {
					mlogf(LOGINFO,getdbgflagpro(DBG_SERVER,0,0,cs->id)," cyc: stale esporadico (gate) ch %04x:%06x:%04x - entregar\n",
						ecm->caid, ecm->provid, ecm->sid);
				}
			}
			else if (anom!=1 && (srctype==DCW_SOURCE_SERVER)) {
				// violacao de padrao/rapidez: marca a fonte (reputacao), entrega a CW
				struct server_data *s = getsrvbyid(srcid&0xffff);
				if (s) { s->cwbad++; s->cwbad_time = GetTickCount(); }
			}
		}
	}

	// v1.55 HALFROTATE: filtro de rotacao por canal+FONTE (anti-fake de periodo)
	// (o arbitro nao passa por aqui: e confiavel por construcao - a comparacao
	// com o stash E a validacao dele)
	// v1.55.2: o stash re-entrado (arbiter_pending==2) ja passou nos filtros
	// na primeira chegada - salta para nao duplicar a validacao (falso positivo
	// da meia carregada contra a propria cadeia ja registada)
	struct server_data *asrv0 = (srctype==DCW_SOURCE_SERVER) ? getsrvbyid(srcid&0xffff) : NULL;
	int from_arbiter0 = asrv0 && asrv0->arbiter;
	int isstashreentry = (ecm->arbiter_pending==2);
	if (!isstashreentry && cs->option.dcw.halfrotate && (srctype==DCW_SOURCE_SERVER) && !from_arbiter0) {
		if (!dcw_rotation_ok(ecm->caid, ecm->provid, ecm->sid, srcid&0xffff, dcw, cs->option.dcw.halfrepeat_ttl)) {
			g_hrot_rej++;
			if (asrv0) { asrv0->cwbad++; asrv0->cwbad_time = GetTickCount(); srv_bad_record(asrv0, ecm->caid, ecm->sid); }
			mlogf(LOGINFO,getdbgflagpro(DBG_SERVER,0,0,cs->id)," hrot: CW fora da rotacao ch %04x:%06x:%04x src %d - a espera de outra fonte\n",
				ecm->caid, ecm->provid, ecm->sid, srctype);
			pthread_mutex_unlock(&prg.lockecm);
			return;
		}
		// v1.63.4: filtro de paridade DESACTIVADO - o saco serve a metade errada
		// com frequencia (lag de 1 periodo); rejeitar esfomeia a box (34% entregas).
		// A regra e valida (cartao clean nunca falha) - reactivar quando houver fonte limpa.
	}

	// v1.55.1 DCW AGREE: consenso - a mesma CW tem de vir de N fontes
	// (com SERVER ASK o fan-out pede a todas em paralelo; sem acordo,
	// o ECM espera pelas restantes e o timeout entrega NOK honesto).
	// Com DCW ARBITER activo, o arbitro E o consenso (este filtro dorme).
	if (!isstashreentry && cs->option.dcw.agree>1 && !cs->option.dcw.arbiter && (srctype==DCW_SOURCE_SERVER) && !from_arbiter0) {
		int agree_need = cs->option.dcw.agree;
		int asked = ecm->server_totalsent;
		if (agree_need > asked) agree_need = asked;
		if (agree_need < 1) agree_need = 1;
		int same = 0;
		int ai;
		uint32_t agrp[8]; int nagrp = 0; // v1.70.23: readers do mesmo backend contam 1x (PROBE LOG ou YES)
		for (ai=0; ai<ecm->server_totalsent; ai++) {
			// v1.63.2 FIX: o dcwcmp16 devolve VERDADEIRO quando IGUAL - o ! inverteu
			// o consenso (contava as fontes que DISCORDAM). Agora conta as iguais.
			if (ecm->server[ai].flag==ECM_SRV_REPLY_GOOD) {
				uint8_t sdcw[16];
				memcpy(sdcw, ecm->server[ai].dcw, 16);
				dcw_profile_xform(cs, ecm, sdcw); // v1.70.19: mesma saida que o dcw recebido
				if ( dcwcmp16(sdcw, dcw) ) {
					// v1.70.23: dedup por backend tambem em PROBE LOG (nao so' YES).
					// A sonda agrupa os readers em LOG na mesma; dois fronts do mesmo
					// gerador deixam de valer 2 no AGREE. Sem exclusao (LOG nao exclui).
					struct server_data *gs = (cs->option.dcw.probe) ? getsrvbyid(ecm->server[ai].srvid) : NULL;
					if ( gs && gs->probe_group && gs->probe_ghave ) {
						int gi, dup = 0;
						for (gi=0; gi<nagrp; gi++) if (agrp[gi]==gs->probe_group) { dup = 1; break; }
						if (dup) continue; // mesmo backend ja contado
						if (nagrp<8) agrp[nagrp++] = gs->probe_group;
					}
					same++;
				}
			}
		}
		if (same >= agree_need) {
			mlogf(LOGINFO,getdbgflagpro(DBG_SERVER,0,0,cs->id)," agree: %d/%d fontes concordam ch %04x:%06x:%04x\n",
				same, agree_need, ecm->caid, ecm->provid, ecm->sid);
			// cai no arbiter/finalizacao
		}
		else {
			g_agree_rej++;
			mlogf(LOGINFO,getdbgflagpro(DBG_SERVER,0,0,cs->id)," agree: so %d/%d ch %04x:%06x:%04x - a espera de mais fontes\n",
				same, agree_need, ecm->caid, ecm->provid, ecm->sid);
			pthread_mutex_unlock(&prg.lockecm);
			return;
		}
	}

	// v1.55 ARBITER: validar a CW contra o reader de confianca (arbiter=yes)
	if (cs->option.dcw.arbiter && cs->option.dcw.arbiter_rate>0 && (srctype==DCW_SOURCE_SERVER)) {
		struct server_data *asrv = getsrvbyid(srcid&0xffff);
		int from_arbiter = asrv && asrv->arbiter;
		if (from_arbiter) {
			if (ecm->arbiter_pending==1) {
				if (memcmp(ecm->cwstash, dcw, 16)) {
					g_arbiter_discorda++;
					ecm->arbiter_pending = 0;
					if (cs->option.dcw.arbiter_serve) {
						mlogf(LOGINFO,getdbgflagpro(DBG_SERVER,0,0,cs->id)," arb: DISCORDA ch %04x:%06x:%04x - entregar a CW do arbitro\n",
							ecm->caid, ecm->provid, ecm->sid);
						// cai no fluxo normal com a CW do arbitro
					}
					else {
						struct server_data *ps = getsrvbyid(ecm->stashsrcid&0xffff);
						if (ps) { srv_nok_record(ps, ecm->caid, ecm->sid); srv_bad_record(ps, ecm->caid, ecm->sid); ps->cwbad++; ps->cwbad_time = GetTickCount(); }
						mlogf(LOGINFO,getdbgflagpro(DBG_SERVER,0,0,cs->id)," arb: DISCORDA ch %04x:%06x:%04x - fonte marcada, CW rejeitada\n",
							ecm->caid, ecm->provid, ecm->sid);
						pthread_mutex_unlock(&prg.lockecm);
						return;
					}
				}
				else {
					g_arbiter_match++;
					ecm->arbiter_pending = 0;
					mlogf(LOGINFO,getdbgflagpro(DBG_SERVER,0,0,cs->id)," arb: CW validada (match) ch %04x:%06x:%04x\n",
						ecm->caid, ecm->provid, ecm->sid);
					// cai no fluxo normal (a CW e igual)
				}
			}
		}
		else if (((ecm->hash % 100) < cs->option.dcw.arbiter_rate)) {
			// v1.61.2 FAIR-SHARE: cliente no tecto -> sem validacao (a CW
			// ja passou o hrot - cai no fluxo normal de entrega)
			int fair_ok = 1;
			uint16_t faircap = ecm->arbiter_max ? ecm->arbiter_max : cs->option.dcw.arbiter_defmax;
			if (faircap) {
				if (!ecm->arbiter_counted) {
					ecm->arbiter_counted = 1;
					fair_ok = arbiter_fairshare_allow(ecm->iplist[0], faircap);
					mlogf(LOGINFO,getdbgflagpro(DBG_SERVER,0,0,cs->id)," fairdbg: cap=%d ip=%08x allow=%d ch %04x:%06x:%04x\n",
						faircap, ecm->iplist[0], fair_ok, ecm->caid, ecm->provid, ecm->sid);
					if (!fair_ok)
						mlogf(LOGINFO,getdbgflagpro(DBG_SERVER,0,0,cs->id)," fair: tecto do arbitro atingido (%d/min) - sem validacao ch %04x:%06x:%04x\n",
							faircap, ecm->caid, ecm->provid, ecm->sid);
				}
			}
			if (fair_ok && ecm->arbiter_pending==0) {
				memcpy(ecm->cwstash, dcw, 16);
				ecm->stashsrctype = srctype;
				ecm->stashsrcid = srcid;
				ecm->arbiter_pending = 1;
				ecm->arbiter_asked = 0;
				ecm->arbiter_time = GetTickCount();
				ecm->checktime = GetTickCount() + 30; // acordar o ecm thread para perguntar ao arbitro
				mlogf(LOGINFO,getdbgflagpro(DBG_SERVER,0,0,cs->id)," arb: CW em validacao ch %04x:%06x:%04x src %d\n",
					ecm->caid, ecm->provid, ecm->sid, srcid&0xffff);
				pthread_mutex_unlock(&prg.lockecm);
				return;
			}
			else if (fair_ok && ecm->arbiter_pending==2) {
				// finalizacao do stash (timeout do arbitro): segue o fluxo normal
			}
			else if (fair_ok) {
				// segunda fonte respondeu enquanto o arbitro valida: ignorar
				pthread_mutex_unlock(&prg.lockecm);
				return;
			}
			// !fair_ok: sem validacao - cair no fluxo normal de entrega
		}
	}

	// filter non-nds halfnulled cw (v1.29: NAGRA 18xx half-null passa - half-cycle legitimo no circuito)
	if ( dcwcmp8(dcw,nullcw) || dcwcmp8(dcw+8,nullcw) ) {
		int isnds = ((ecm->caid>>8)==9);
		int isnagra = (ecm->caid>=0x1813)&&(ecm->caid<=0x1a12);
		if (!isnds && !isnagra) {
			pthread_mutex_unlock(&prg.lockecm);
			return;
		}
		if (isnds) {
			int swap = 0;
#ifdef DCWSWAP
			if (cs)	if (cs->option.dcw.swap) swap = 1;
#endif
			if ( !dcwcheck_nds( ecm, dcw, swap) ) {
				pthread_mutex_unlock(&prg.lockecm);
				return;
			}
		}
	}

#ifdef CHECK_NEXTDCW
	if (cs->option.dcw.check && !cs->option.dcw.halfnulled) {
		int check = checkfreeze_setdcw(ecm,dcw);
		if (check==0) {
			ecm->lastdecode.error++;
			pthread_mutex_unlock(&prg.lockecm);
			return;
		}
		else if (check==1) {
			ecm->lastdecode.counter = 0;
			ecm->lastdecode.cwcycle = 0;
		}
		else if (check&2) {
			ecm->lastdecode.counter++;
			if (check&4) ecm->lastdecode.cwcycle = '1';
			else ecm->lastdecode.cwcycle = '0';
		}
	}
#endif

#ifdef TESTCHANNEL
	int testchannel = ( (ecm->caid==cfg.testchn.caid) && (ecm->provid==cfg.testchn.provid) && (ecm->sid==cfg.testchn.sid) );
	if (testchannel) {
		char dump[64];
		array2hex( dcw, dump, 16);
		char temp[512];
		src2string(srctype, srcid, temp);
		mlogf(LOGINFO,0," =(setdcw)= from %s ch %04x:%06x:%04x/%02x:%08x => %s\n", temp, ecm->caid, ecm->provid, ecm->sid, ecm->ecm[0], ecm->hash, dump);
	}
#endif

	ecm->statusmsg = "Decode Success";
	int instant = (ecm->dcwstatus==STAT_DCW_WAITCACHE);
	ecm->dcwsrctype = srctype;
	ecm->dcwsrcid = srcid;
	ecm->dcwstatus = STAT_DCW_SUCCESS;
	ecm->checktime = 0;
	deadchan_answer( ecm->caid, ecm->provid, ecm->sid ); // v1.48: canal respondeu -> vivo
	verdict_serve( ecm->caid, ecm->provid, ecm->sid, dcw, srctype, srcid ); // v1.48: anel de veredicto
	sheep_serve( ecm->caid, ecm->provid, ecm->sid, dcw, srctype, srcid ); // v1.63: detector da ovelha
	if (srctype==DCW_SOURCE_SERVER) { // v1.49: consumo do orcamento da fonte
		struct server_data *bs = getsrvbyid(srcid&0xffff);
		if (bs) srv_budget_add(bs);
	}
	ecm->waitserver = 0;
	sid_newecm(ecm);
	memcpy( ecm->cw, dcw, 16 );


	// DEDUP: entregar o CW aos followers deste leader (mesma chave ECM)
	ECM_DATA *flist[128];
	int nbf = 0;
	ECM_DATA *f = ecm->dedupnext;
	while (f && (nbf<128)) {
		ECM_DATA *fn = f->dedupnext;
		if ( (f->dedupleader==ecm) && (f->dcwstatus==STAT_DCW_WAITDEDUP) ) {
			f->dedupleader = NULL;
			f->statusmsg = "Decode Success";
			f->dcwsrctype = srctype;
			f->dcwsrcid = srcid;
			f->dcwstatus = STAT_DCW_SUCCESS;
			f->checktime = 0;
			f->waitserver = 0;
			memcpy( f->cw, dcw, 16 );
			sid_newecm(f);
			flist[nbf++] = f;
		}
		f = fn;
	}
	ecm->dedupnext = NULL;

	pthread_mutex_unlock(&prg.lockecm);

	// Check timeout
	uint32_t ecmtime = GetTickCount()-ecm->recvtime;
	 //////if ( ecmtime > cs->option.dcw.timeout*ecm->period ) return;
	chanhealth_record_cw(ecm->caid, ecm->sid, ecmtime); // v1.70.27: latencia percebida pelo cliente por canal
	// Send DCW to clients
	clients_check_sendcw(ecm);

	// DEDUP: enviar o CW aos clientes dos followers
	{
		int i;
		for (i=0; i<nbf; i++) {
			clients_check_sendcw(flist[i]);
			cs->ecmok++;
		}
	}

	// Update Stat
	cs->ecmok++;
	cs->ecmoktime += ecmtime;
	int time = (ecmtime+50)/100;
	if (time<99) cs->ttime[time]++; else cs->ttime[99]++;

	// CWFEED (estudo de CWs): registar CW entregue (pos-transform)
	cwfeed_add(ecm->caid, ecm->provid, ecm->sid, ecm->ecm, ecm->ecmlen, dcw, 16,
		(uint16_t)(ecmtime%60000), 1, 0,
		(srctype==DCW_SOURCE_SERVER)?(srcid&0xffff):0, 0);

	if (srctype==DCW_SOURCE_CACHE) {
		if (srcid&PEER_CSP) { // Cache
			struct cachepeer_data *peer = getpeerbyid(srcid&0xffff);
			if (peer) {
				// setup peer last used cache
				peer->lastcaid = ecm->caid;
				peer->lastprov = ecm->provid;
				peer->lastsid = ecm->sid;
				peer->lastdecodetime = ecmtime;
				// add to profiles hits
				peer_hitprofile( peer, cs->id );
				peer->hitnb++;
				cs->hits.csp++;
				cfg.cache.hits++;
				if (instant) {
					peer->ihitnb++;
					cs->hits.instant.csp++;
					cfg.cache.ihits++;
				}
			}
			if (time<99) cs->ttimecache[time]++; else cs->ttimecache[99]++;
		}

#ifdef CACHEEX
		else if (srcid&PEER_CCCAM_CLIENT) { // Cacheex
			struct cc_client_data *cli = getcecccamclientbyid(srcid&0xffff);
			if (cli) {
				// setup client last used cache
				cli->cacheex.lastcaid = ecm->caid;
				cli->cacheex.lastprov = ecm->provid;
				cli->cacheex.lastsid = ecm->sid;
				cli->cacheex.lastdecodetime = ecmtime;
				// add to profiles hits
				cacheex_cccam_hitprofile( cli, cs->id );
				cli->cacheex.hits++;
				cs->hits.cacheex++;
				cfg.cacheex.hits++;
				if (instant) {
					cfg.cacheex.ihits++;
					cs->hits.instant.cacheex++;
					cli->cacheex.ihits++;
				}
			}
			if (time<99) cs->ttimecacheex[time]++; else cs->ttimecacheex[99]++;
		}

		else if (srcid&PEER_CACHEEX_SERVER) {
			struct server_data *srv = getcesrvbyid( srcid&0xffff );
			if (srv) {
				// setup client last used cache
				srv->cacheex.lastcaid = ecm->caid;
				srv->cacheex.lastprov = ecm->provid;
				srv->cacheex.lastsid = ecm->sid;
				srv->cacheex.lastdecodetime = ecmtime;
				// add to profiles hits
				cacheex_server_hitprofile( srv, cs->id );
				srv->cacheex.hits++;
				cs->hits.cacheex++;
				cfg.cacheex.hits++;
				if (instant) {
					cfg.cacheex.ihits++;
					cs->hits.instant.cacheex++;
					srv->cacheex.ihits++;
				}
			}
			if (time<99) cs->ttimecacheex[time]++; else cs->ttimecacheex[99]++;
		}
#endif
	}
	else if (srctype==DCW_SOURCE_SERVER) {
		struct server_data *srv = getsrvbyid( srcid&0xffff );
		if (srv) srv->hits++;
		if (time<99) cs->ttimecards[time]++; else cs->ttimecards[99]++;
	}
#ifdef SRV_CSCACHE
	else if (srctype==DCW_SOURCE_CSCLIENT) {
		struct cs_client_data *cli = getnewcamdclientbyid( srcid&0xffff );
		if (cli) cli->cachedcw++;
		if (time<99) cs->ttimeclients[time]++; else cs->ttimeclients[99]++;
	}
	else if (srctype==DCW_SOURCE_MGCLIENT) {
		struct mg_client_data *cli = getmgcamdclientbyid( srcid&0xffff );
		if (cli) cli->cachedcw++;
		if (time<99) cs->ttimeclients[time]++; else cs->ttimeclients[99]++;
	}
#endif

#ifdef CACHEEX
	// Send DCW to CACHE-EX servers
	if ( cs->option.fallowcacheex )
	if (ecmtime<cs->option.cacheexvalidtime) { // only for ecm with low time
		pipe_send_cacheex_push_out(ecm);
	}
#endif

	// Send DCW to Cache if not sent
	if ( cs->option.fallowcache && cs->option.cachesendrep && !(ecm->cachestatus&ECM_CACHE_REP) ) {
		//if (ecm->from!=ECM_FROM_CACHEEX)
		pipe_cache_reply(ecm,cs); //Send Good Cache Reply
		ecm->cachestatus |= ECM_CACHE_REP;
	}

#ifdef CLI_CSCACHE
	// Send to Newcamd Cached Servers
	int i;
	for( i=0; i<20; i++ ) {
		if (!ecm->server[i].srvid) break;
		if (ecm->server[i].flag==ECM_SRV_REQUEST) {
			struct server_data *srv = getsrvbyid(ecm->server[i].srvid);
			if (!srv) continue;
			if (!srv->busy) continue;
			if ( (srv->type==TYPE_NEWCAMD)&&(srv->cscached) ) { // Send DCW to server
				struct cs_custom_data srvcd;
				unsigned char buf[32];
				srvcd.msgid = srv->ecm.msgid;
				srvcd.caid = ecm->caid;
				srvcd.sid = ecm->sid;
				srvcd.provid = ecm->provid;
				buf[0] = ecm->ecm[0] | 0x40; // 0xC0 | 0xC1
				buf[2] = 0x10;
				memcpy(&buf[3], &ecm->cw,16);
				if ( !cs_message_send( srv->handle, &srvcd, buf, 19, srv->sessionkey) ) disconnect_srv( srv );
			}
		}
	}
#endif
}





inline int get_setdcwdata(uint8_t *buf, void *ecm, uint8_t *dcw, int *srctype, int *srcid)
{
	int index = 1;
	memcpy(srctype, buf+index, sizeof(int) );
	index += sizeof(int);
	memcpy(srcid, buf+index, sizeof(int) );
	index += sizeof(int);
	memcpy( ecm, buf+index, sizeof(void*) );
	index += sizeof(void*);
	memcpy( dcw, buf+index, 16 );
	index+=16;
	return index;
}

int put_setdcwdata(uint8_t *buf, ECM_DATA *ecm, uint8_t *dcw, int srctype, int srcid )
{
	buf[0] = 55;
	int index = 1;
	memcpy(buf+index, &srctype, sizeof(int) );
	index += sizeof(int);
	memcpy(buf+index, &srcid, sizeof(int) );
	index += sizeof(int);
	memcpy( buf+index, &ecm, sizeof(void*) );
	index += sizeof(void*);
	memcpy( buf+index, dcw, 16 );
	index+=16;
	return index;
}


void ecm_setdcw( ECM_DATA *ecm, uint8_t dcw[16], int srctype, int srcid )
{
	uint8_t buf[64];
	int len = put_setdcwdata(buf, ecm, dcw, srctype, srcid );
	pipe_send( dcwpipe[1], buf, len);
}

void *setdcw_thread(void *param)
{

	prg.pid_setdcw = syscall(SYS_gettid);
	prg.tid_setdcw = pthread_self();
	prctl(PR_SET_NAME,"Set DCW",0,0,0);

	struct pollfd pfd;
	while (1) {
		pfd.fd = dcwpipe[0];
		pfd.events = POLLIN | POLLPRI;
		int retval = poll(&pfd, 1, 3000);
		if ( retval>0 ) {
			uint8_t buf[64];
			int len = pipe_recv( dcwpipe[0], buf);
			if (len>0) {
				ECM_DATA *ecm;
				uint8_t dcw[16];
				int srctype;
				int srcid;
				get_setdcwdata(buf, &ecm, dcw, &srctype, &srcid);
				ecm_setdcwdata( ecm, dcw, srctype, srcid );
			}
		}
	}
}

