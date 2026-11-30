///////////////////////////////////////////////////////////////////////////////
// v1.71 DCW PROBE - sondas de integridade dos readers (Newcamd e CCcam)
//
// Um card verdadeiro tem duas propriedades que um emulador/gerador nao tem:
//  1) NAO responde com CW a uma ECM invalida (payload aleatorio)
//  2) devolve SEMPRE a mesma CW para a mesma ECM (CW = f(ECM), nao do tempo)
// Estas duas propriedades testam-se so com pedidos, sem comparar com um card.
//
// A sonda corre logo apos uma resposta boa do reader (reader livre, sem
// disputar o canal com um ECM real):
//   estagio 0: ECM lixo  = ECM real recente com os bytes [12..] aleatorios
//              (todos os readers da mesma ronda recebem o mesmo lixo)
//   estagio 1: repeticao = a mesma ECM real guardada >= 45 s antes
// DCW PROBE: LOG    -> so regista e conta
// DCW PROBE: YES    -> alem disso, o reader que responde ao lixo e' excluido
//                      nesse caid e o DCW AGREE conta grupos de backend, nao servers
///////////////////////////////////////////////////////////////////////////////

#ifdef CCCAM_CLI
int cc_sendecm_srv(struct server_data *srv, ECM_DATA *ecm); // cli-cccam.c (incluido depois deste ficheiro)
#endif

#define PROBE_KIND_GARBAGE 1
#define PROBE_KIND_REPLAY  2

static uint32_t probe_prng( uint32_t *s )
{
	*s = (*s) * 1664525u + 1013904223u;
	return (*s) >> 8;
}

static void probe_srvname( struct server_data *srv, char *out, int outsz )
{
	if ( srv->host ) snprintf( out, outsz, "%s:%d", srv->host->name, srv->port );
	else snprintf( out, outsz, "srv%u", srv->id );
}

// intervalo entre rondas (ms)
static uint32_t probe_interval_ms( struct cardserver_data *cs )
{
	uint32_t s = cs->option.dcw.probe_interval;
	if (s<60) s = 300;
	if (s>3600) s = 3600;
	return s*1000;
}

// envio do pedido conforme o protocolo do reader (so os tipos que decifram: newcamd e cccam)
static int probe_dispatch( struct cardserver_data *cs, struct server_data *srv, ECM_DATA *p )
{
	if (srv->type==TYPE_NEWCAMD) return cs_sendecm_srv( cs, srv, p );
#ifdef CCCAM_CLI
	if (srv->type==TYPE_CCCAM) return cc_sendecm_srv( srv, p );
#endif
	return 0;
}

// envia uma sonda ao reader. Chamar com prg.lockecm e o reader livre.
static int probe_send( struct server_data *srv, struct cardserver_data *cs, int kind,
	uint16_t caid, uint32_t provid, uint16_t sid, uint8_t *src, int len )
{
	uint32_t ticks = GetTickCount();
	ECM_DATA *p = srv->probe_ecm;
	uint32_t round = ticks / probe_interval_ms(cs);
	if (!p) {
		p = (ECM_DATA*)malloc( sizeof(ECM_DATA) );
		if (!p) return 0;
		srv->probe_ecm = p;
	}
	memset( p, 0, sizeof(ECM_DATA) );
	p->cs = cs;
	p->caid = caid;
	p->provid = provid;
	p->sid = sid;
	p->ecmlen = len;
	memcpy( p->ecm, src, len );
	if (kind==PROBE_KIND_GARBAGE) {
		// mesmo lixo para todos os readers da ronda (permite agrupar backends)
		uint32_t seed = (round*2654435761u) ^ caid;
		int i;
		for (i=12; i<len; i++) p->ecm[i] = (uint8_t)probe_prng(&seed);
	}
	p->hash = hashCode( p->ecm+3, len-3 );
	// CCcam: o pedido leva o id do card (share) que cobre este caid
	if (srv->type==TYPE_CCCAM) {
		struct cs_card_data *c = srv->card;
		uint32_t cid = 0;
		while (c) { if (c->caid==caid) { cid = c->shareid; break; } c = c->next; }
		if (!cid) return 0;
		srv->busycardid = cid;
	}
	if ( probe_dispatch( cs, srv, p ) > 0 ) {
		char nm[96];
		probe_srvname(srv, nm, sizeof(nm));
		srv->busy = 1;
		srv->lastecmtime = ticks;
		srv->ecm.request = p;
		srv->ecm.hash = p->hash;
		srv->probe_active = kind;
		srv->probe_time = ticks;
		if (kind==PROBE_KIND_GARBAGE) srv->probe_round = round;
		mlogf( LOGINFO, getdbgflag(DBG_SERVER,0,srv->id), " probe: -> %s ao reader (%s) ch %04x:%06x:%04x-%d\n",
			(kind==PROBE_KIND_GARBAGE) ? "ECM lixo" : "ECM repetida", nm, caid, provid, sid, len );
		return 1;
	}
	return 0;
}

// Chamado (com prg.lockecm) depois de uma CW boa de um reader newcamd para uma ECM real.
void probe_after_good( struct server_data *srv, ECM_DATA *ecm, uint8_t *cw )
{
	uint32_t ticks = GetTickCount();
	struct cardserver_data *cs = ecm ? ecm->cs : NULL;
	if (!cs || !cs->option.dcw.probe) return;
	if ( (srv->type!=TYPE_NEWCAMD && srv->type!=TYPE_CCCAM) || srv->handle<=0 ) return;
	if (srv->busy || srv->probe_active) return;
	if (ecm==srv->probe_ecm) return;
	if (ecm->ecmlen<24 || ecm->ecmlen>MAX_ECM_SIZE) return;

	// 1a vez neste reader: agenda a primeira ronda (espalhada por reader)
	if (!srv->probe_next) {
		srv->probe_next = ticks + 60000 + ((srv->id*7919u) % 30000);
		if (!srv->probe_next) srv->probe_next = 1;
		return;
	}
	if ( (int32_t)(ticks - srv->probe_next) < 0 ) return;

	if (srv->probe_stage==0) {
		// guarda a ECM real + CW para a sonda de repeticao e envia o lixo
		srv->probe_keep.caid = ecm->caid;
		srv->probe_keep.provid = ecm->provid;
		srv->probe_keep.sid = ecm->sid;
		srv->probe_keep.len = ecm->ecmlen;
		memcpy( srv->probe_keep.ecm, ecm->ecm, ecm->ecmlen );
		memcpy( srv->probe_keep.cw, cw, 16 );
		srv->probe_keep.time = ticks;
		if ( probe_send( srv, cs, PROBE_KIND_GARBAGE, ecm->caid, ecm->provid, ecm->sid, ecm->ecm, ecm->ecmlen ) ) {
			srv->probe_stage = 1;
			srv->probe_next = ticks + PROBE_REPLAY_MIN + 15000; // repeticao daqui a ~60 s
		}
		else srv->probe_next = ticks + 30000;
	}
	else {
		if ( !srv->probe_keep.len || (ticks - srv->probe_keep.time) < PROBE_REPLAY_MIN ) { srv->probe_next = ticks + 5000; return; }
		if ( probe_send( srv, cs, PROBE_KIND_REPLAY, srv->probe_keep.caid, srv->probe_keep.provid, srv->probe_keep.sid,
				srv->probe_keep.ecm, srv->probe_keep.len ) ) {
			srv->probe_stage = 0;
			srv->probe_next = ticks + probe_interval_ms(cs);
		}
		else srv->probe_next = ticks + 30000;
	}
}

// Agrupa readers que devolvem a mesma CW ao mesmo lixo na mesma ronda (= mesmo backend)
static void probe_group_update( struct server_data *srv )
{
	struct server_data *o = cfg.server;
	uint32_t gid = srv->id;
	while (o) {
		if ( o!=srv && o->probe_ghave && o->probe_round==srv->probe_round && !memcmp(o->probe_gcw, srv->probe_gcw, 16) ) {
			if (o->probe_group && o->probe_group<gid) gid = o->probe_group;
			else if (o->id<gid) gid = o->id;
		}
		o = o->next;
	}
	if (gid!=srv->id || srv->probe_group) {
		o = cfg.server;
		while (o) {
			if ( o==srv || (o->probe_ghave && o->probe_round==srv->probe_round && !memcmp(o->probe_gcw, srv->probe_gcw, 16)) ) o->probe_group = gid;
			o = o->next;
		}
	}
}

// Resposta a uma sonda. cw==NULL: o reader respondeu NOK (sem CW).
// Chamar com prg.lockecm. O reader ja foi libertado (busy=0) pelo chamador.
void probe_reply( struct server_data *srv, ECM_DATA *ecm, uint8_t *cw )
{
	char nm[96], hex[64]; // 16 bytes em hex = 48 chars + NUL (array2hex: 3 chars/byte); hex[40] estourava a pilha
	int kind = srv->probe_active;
	uint32_t ms = GetTickCount() - srv->probe_time;
	probe_srvname(srv, nm, sizeof(nm));
	srv->probe_active = 0;
	srv->ecm.request = NULL;
	if (cw) array2hex( cw, hex, 16 ); else hex[0] = 0;

	if (kind==PROBE_KIND_GARBAGE) {
		if (cw) {
			srv->probe_garb_ans++;
			srv->probe_fake = 1;
			srv->probe_fake_caid = ecm->caid;
			memcpy( srv->probe_gcw, cw, 16 );
			srv->probe_ghave = 1;
			probe_group_update( srv );
			mlogf( LOGWARNING, getdbgflag(DBG_SERVER,0,srv->id), " probe: reader (%s) RESPONDEU CW a ECM lixo ch %04x:%06x:%04x (%dms) cw=%s -> NAO decifra (emulador/gerador) grupo=%u%s\n",
				nm, ecm->caid, ecm->provid, ecm->sid, (int)ms, hex, srv->probe_group,
				(ecm->cs && ecm->cs->option.dcw.probe==2) ? " [EXCLUIDO neste caid]" : " [modo LOG]" );
		}
		else {
			srv->probe_garb_nok++;
			srv->probe_fake = 0;
			srv->probe_ghave = 0;
			srv->probe_group = 0;
			mlogf( LOGINFO, getdbgflag(DBG_SERVER,0,srv->id), " probe: reader (%s) recusou a ECM lixo ch %04x:%06x:%04x (%dms) -> comportamento de card real\n",
				nm, ecm->caid, ecm->provid, ecm->sid, (int)ms );
		}
	}
	else if (kind==PROBE_KIND_REPLAY) {
		if (!cw) {
			srv->probe_rep_nok++;
			mlogf( LOGINFO, getdbgflag(DBG_SERVER,0,srv->id), " probe: reader (%s) nao devolveu CW na ECM repetida ch %04x:%06x:%04x (inconclusivo)\n",
				nm, ecm->caid, ecm->provid, ecm->sid );
		}
		else if ( !memcmp(cw, srv->probe_keep.cw, 16) ) {
			srv->probe_rep_same++;
			mlogf( LOGINFO, getdbgflag(DBG_SERVER,0,srv->id), " probe: reader (%s) deu a MESMA CW na ECM repetida ch %04x:%06x:%04x (%dms) -> consistente\n",
				nm, ecm->caid, ecm->provid, ecm->sid, (int)ms );
		}
		else {
			srv->probe_rep_diff++;
			mlogf( LOGWARNING, getdbgflag(DBG_SERVER,0,srv->id), " probe: reader (%s) deu CW DIFERENTE para a mesma ECM ch %04x:%06x:%04x (%dms) cw=%s -> CW depende do tempo (emulador/gerador)\n",
				nm, ecm->caid, ecm->provid, ecm->sid, (int)ms, hex );
		}
	}
}

// Sonda sem resposta dentro do tempo: liberta o reader SEM o desligar.
// (um card real pode simplesmente nao responder a lixo; e' o resultado esperado)
void probe_timeout( struct server_data *srv )
{
	char nm[96];
	int kind = srv->probe_active;
	ECM_DATA *p = srv->probe_ecm;
	probe_srvname(srv, nm, sizeof(nm));
	if (kind==PROBE_KIND_GARBAGE) {
		srv->probe_garb_nok++;
		srv->probe_fake = 0;
		srv->probe_ghave = 0;
		srv->probe_group = 0;
		mlogf( LOGINFO, getdbgflag(DBG_SERVER,0,srv->id), " probe: reader (%s) sem resposta a ECM lixo (%d ms) -> comportamento de card real\n", nm, PROBE_TIMEOUT );
	}
	else if (kind==PROBE_KIND_REPLAY) {
		srv->probe_rep_nok++;
		mlogf( LOGINFO, getdbgflag(DBG_SERVER,0,srv->id), " probe: reader (%s) sem resposta a ECM repetida (inconclusivo)\n", nm );
	}
	(void)p;
	srv->probe_active = 0;
	srv->ecm.request = NULL;
	srv->busy = 0;
}

// Re-teste de um reader ja marcado como falso (sem trafego real nao haveria nova sonda):
// chamado pela selecao de servers (reader livre, com um ECM real como molde do cabecalho).
void probe_retest( struct server_data *srv, struct cardserver_data *cs, ECM_DATA *ecm )
{
	uint32_t ticks = GetTickCount();
	if (ecm->ecmlen<24 || ecm->ecmlen>MAX_ECM_SIZE) return;
	if ( probe_send( srv, cs, PROBE_KIND_GARBAGE, ecm->caid, ecm->provid, ecm->sid, ecm->ecm, ecm->ecmlen ) )
		srv->probe_next = ticks + probe_interval_ms(cs);
	else srv->probe_next = ticks + 30000;
}
