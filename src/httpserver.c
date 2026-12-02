#include "common.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdarg.h>
#include <unistd.h>

// protection.c (unidade do main.c) - prototipos usados na GUI
void prot_event_add(const char *fmt, ...);
char *prot_event_get(int n, unsigned int *age_ms);
unsigned int prot_uptime_ticks(void);

#include <netinet/in.h>
#include <arpa/inet.h>
#include <netdb.h>
#include <signal.h>
#include <errno.h>
#include <pthread.h>

// setdcw.c (unidade do th-ecm.c) - v1.48 veredicto
int verdict_report(uint16_t caid, uint32_t provid, uint16_t sid, uint8_t *cw, int ok);
#include <poll.h>
#include <sys/prctl.h>
#include <poll.h>
#include <sys/stat.h>

// fix v1.80.1: a GUI grava os .cfg em "<ficheiro>.tmp" + rename(). O ficheiro novo ficava root:root 644 e
// tirava o acesso a quem editava o original (ex.: o CRMpanel, que corre como utilizador proprio e
// escreve por grupo -> "EACCES: permission denied"). Copia dono, grupo e permissoes do original.
static void cfg_keep_perms(const char *orig, const char *tmp)
{
	struct stat st;
	if (stat(orig, &st)!=0) return; // original ainda nao existe: fica como esta
	if (chown(tmp, st.st_uid, st.st_gid)!=0) { /* sem privilegios: ignora */ }
	chmod(tmp, st.st_mode & 07777);
}

#include "debug.h"
#include "convert.h"
#include "tools.h"
#include "threads.h"
#include "ecmdata.h"

#ifdef CCCAM
#include "msg-cccam.h"
#endif

#include "config.h"
#include "sockets.h"

#include "httpserver.h"
#include "httpbuffer.c"
#include "dyn_buffer.c"

#include "main.h"
#include "ipblock.h"

const unsigned char *boyermoore_horspool_memmem(const unsigned char* haystack, ssize_t hlen, const unsigned char* needle, ssize_t nlen);

#include "country.c"
#include "httpstyle.c"



#define HTTP_GET  0
#define HTTP_POST 1
#define MAXHEADERS 20
// v1.70.13: cabecalhos HTTP do pedido. Atras do nginx entram +4 cabecalhos e o Cookie (enviado no fim pelo browser)
// caia fora dos 20 -> a sessao nao era lida e a GUI voltava sempre ao login. O array e compacto (nome 48 B)
// para nao aumentar a stack da thread (http_request vive na stack de gererClient).
#define MAXREQHEADERS 32
#define HDR_NAME_MAX  48
#define HDR_VALUE_MAX 512

struct cs_client_data *getnewcamdclientbyid(uint32_t id);
struct cccam_server_data *getcccamserverbyid(uint32_t id);
struct cc_client_data *getcccamclientbyid(uint32_t id);
struct cc_client_data *getcccamclientbyname(struct cccam_server_data *cccam, char *name);
#ifdef MGCAMD_SRV
struct mgcamdserver_data *getmgcamdserverbyid(uint32_t id);
struct mg_client_data *getmgcamdclientbyid(uint32_t id);
struct mg_client_data *getmgcamdclientbyname(struct mgcamdserver_data *mgcamd, char *name);
void mg_disconnect_cli(struct mg_client_data *cli);
#endif

extern char *base64_pdecode(const char *in, char *out);

// fix v1.70.10: http_send_redirect() so' e' definido mais abaixo neste ficheiro (~linha 3227);
// http_send_cs378x_client/http_send_camd35_client (mais acima) passaram a chama-la (fix do
// "Client not found"). O gcc do sandbox tolera o uso antes da definicao (so' avisa), mas o
// clang/zig usado no build Windows da' erro de "conflicting types" por a declaracao implicita
// (int) nao coincidir com a definicao real (void). Prototipo adicionado para compilar em ambos.
void http_send_redirect(int sock, char *location);


#define LIST_ACTIVE       0
#define LIST_CONNECTED    1
#define LIST_DISCONNECTED 2
#define LIST_ALL          3


#define ACTION_PAGE     0
#define ACTION_DIV      1
#define ACTION_ROW      2
#define ACTION_XML      3
#define ACTION_DISABLE  4
#define ACTION_ENABLE   5
#define ACTION_STATUS   6
#define ACTION_DEBUG    7
#define ACTION_UPDATE   8
#define ACTION_DBGINFO  9
#define ACTION_DELETE   10 // v1.51: DELETE persistente (escreve no ficheiro de config)

// v1.51: prototipos dos helpers de UI (definidos mais abaixo)
void http_age_str(uint32_t sec, char *out, int outsz);
void http_key14hex(const uint8_t *key, char *out, int outsz);
char *programid(unsigned int id);
#define ACTION_JSON     31



char HTTP_UPDATE_DIV[] = "\nvar autorefresh=%d;\nvar pollUrl='%s';\nvar requestError = 0;\nif (window.mcsP) mcsP.url = pollUrl;\nfunction setautorefresh(t)\n{\n\tif (window.mcsPollInit) mcsPollInit(t, pollUrl);\n}\nfunction updateDiv()\n{\n\tif (window.mcsPollNow) mcsPollNow(pollUrl);\n}\nfunction autoTick()\n{\n\tupdateDiv();\n}\nwindow.addEventListener('load', function(){ setautorefresh(autorefresh); });\n";
char HTTP_UPDATE_ROW[] = "\nvar idx = 0;\nvar tupdateRow;\n\nfunction setupdateRow(id)\n{\n	clearTimeout(tupdateRow);\n	idx = id;\n	if (id>0) tupdateRow = setTimeout('updateRow()',1000);\n}\n\nvar lastidx = 0;\nvar requestError = 0;\nfunction updateRow()\n{\n	if (lastidx!=idx) {\n		requestError = 0;\n		lastidx = idx;\n	}\n	if ( !requestError && (idx>0) ) {\n		var httpRequest;\n		try {\n			httpRequest = new XMLHttpRequest();  // Mozilla, Safari, etc\n		}\n		catch(trymicrosoft) {\n			try {\n				httpRequest = new ActiveXObject('Msxml2.XMLHTTP');\n			}\n			catch(oldermicrosoft) {\n				try {\n					httpRequest = new ActiveXObject('Microsoft.XMLHTTP');\n				}\n				catch(failed) {\n					httpRequest = false;\n				}\n			}\n		}\n		if (!httpRequest) {\n			alert('Your browser does not support Ajax.');\n			return false;\n		}\n		var savedidx = idx;\n		// Action http_request\n		httpRequest.onreadystatechange = function()\n		{\n			if (httpRequest.readyState == 4) {\n				if (httpRequest.status == 200) {\n					requestError=0;\n					xmlupdateRow( httpRequest.responseXML, 'Row'+savedidx );\n				}\n				else {\n					requestError++;\n				}\n			}\n		}\n		httpRequest.open('GET', %s, true);\n		httpRequest.send(null);\n		requestError++;\n	}\n}\n\n// v1.51: autorefresh por LINHA (o timer chama esta funcao com o id da row)\nfunction autorefreshRow(rid)\n{\n	var id = parseInt(rid.substring(3));\n	if (!id || isNaN(id)) return;\n	lastidx = 0;\n	requestError = 0;\n	idx = id;\n	updateRow();\n}\n";


char *getcountrycodebyip(uint32_t ip)
{
	struct ip2country_data *data= cfg.ip2country;
	ip = (ip>>24&0xFF)|(ip>>8&0xFF00)|(ip<<8&0xFF0000)|(ip<<24&0xFF000000);  // from little endian -> big endian
	while (data) {
		if ( (ip>=data->ipstart)&&(ip<=data->ipend) ) return data->code;
		data = data->next;
	}
	return NULL;
}

int isblockedip(uint32_t ip)
{
	if (ipblock_check(ip)) return 1; // lista de IPs bloqueados (Iptables)
	if (!cfg.blockcountry[0][0]) return 0; // accept
	char *p = getcountrycodebyip(ip);
	if (p) {
		int i;
		for(i=0; i<512; i++) {
			if (!cfg.blockcountry[i][0]) break;
			if ( !strcmp(cfg.blockcountry[i], p) ) return 1; // block
		}
	}
	return 0; // accept
}

char *getcountryname(char *code)
{
	int i;
	for(i=0; i<MAX_COUNTRY_IMAGES; i++) {
		if ( !strcmp(country_images[i].code, code) ) return country_images[i].name;
	}
	return NULL;
}

struct cachepeer_data *getpeerbyid(int id);
struct server_data *getsrvbyid(uint32_t id);
void cc_disconnect_cli(struct cc_client_data *cli);
char *src2string(int srctype, int srcid, char *ret);

typedef struct
{
	char name[256];
	char value[512];
} http_get;

typedef struct
{
	char name[HDR_NAME_MAX];
	char value[HDR_VALUE_MAX];
} http_hdr;

typedef struct 
{
	int sock;
	uint32_t ip;
	struct dyn_buffer dbf;
	int type;//= (HTTP_GET/HTTP_POST)
	char path[512];
	char file[512];
	int http_version;//(0:1.0,1:1.1)
	char Host[100];//(localhost:9999)
	int Connection;//(1:keep-alive, 0:close);
	http_get getlist[MAXHEADERS];
	int getcount;
	http_get postlist[MAXHEADERS];
	int postcount;
	http_hdr headers[MAXREQHEADERS];
	int hdrcount;

} http_request;

void buf2str( char *dest, char *start, char *end)
{
  while (*start==' ') start++;
  while (start<=end)
  {
	*dest=*start;
	start++;
	dest++;
  }
  *dest='\0';
}

// copia [start..end] para dest (tamanho destsz), truncando; nunca escreve fora de dest
static void buf2str_n( char *dest, size_t destsz, char *start, char *end)
{
  size_t n = 0;
  while (*start==' ') start++;
  while (start<=end && n+1<destsz) dest[n++] = *start++;
  dest[n] = '\0';
}

///////////////////////////////////////////////////////////////////////////////
char *isset_get(http_request *req, char *name)
{
  int i;
  char *n,*v;
  for(i=0; i<req->getcount; i++) {
    n = req->getlist[i].name;
    v = req->getlist[i].value;
    if (!strcmp(name, n)) {
		//printf("[$_GET] Name: '%s'    Value :'%s'\n", n,v);
		return v;
	}
  }
  return NULL;
}


///////////////////////////////////////////////////////////////////////////////
char *isset_header(http_request *req, char *name)
{
  int i;
  char *n,*v;
  //printf("Searching '%s'\n", name);
  for(i=0; i<req->hdrcount; i++) {
	//printf("[HEADER] Name: '%s'    Value :'%s'\n", req->headers[i].name, req->headers[i].value);
    n = req->headers[i].name;
    v = req->headers[i].value;
    if (!strcmp(name, n)) return v;
  }
  return NULL;
}

///////////////////////////////////////////////////////////////////////////////
void explode_get(http_request *req, char *get) // Get Variables
{
  char *end,*a;
  int i;
  i=0;
  //mlogf(LOGDEBUG,getdbgflag(DBG_HTTP,0,0),"explode_get()\n");
  while ( (end=strchr(get, '&')) ) 
  {
	*end = '\0';
        if (i>=MAXHEADERS-1) break; // v1.61: limite real do array (era 9 - cortava params do editor popup)
	if ( (a=strchr(get, '=')) ) {
	  *a='\0';
	  strncpy(req->getlist[i].name,get,255); 
	  strncpy(req->getlist[i].value,a+1,255);
	  //printf("$_GET['%s'] = '%s'\n",req->getlist[i].name,req->getlist[i].value);
	  i++;
	}
	get=end+1;
  }
  if ( (a=strchr(get, '=')) ) {
    *a='\0';
    strncpy(req->getlist[i].name,get,255);
    strncpy(req->getlist[i].value,a+1,255);
    //printf("$_GET['%s'] = '%s'\n",req->getlist[i].name,req->getlist[i].value);
    i++;
  }
  req->getcount=i;
}

///////////////////////////////////////////////////////////////////////////////
void explode_post(http_request *req, char *post)
{
  char *end,*a;
  int i;
  i=0;
  while ( (end=strchr(post, '&')) && i<MAXHEADERS ) 
  {
	*end = '\0';
	if ( (a=strchr(post, '=')) ) {
	  *a='\0';
	  strncpy(req->postlist[i].name,post,255); 
	  strncpy(req->postlist[i].value,a+1,255);
	  //printf("$_POST['%s'] = '%s'\n",req->postlist[i].name,req->postlist[i].value);
	  i++;
	}
	post=end+1;
  }
  if ( (a=strchr(post, '=')) && i<MAXHEADERS ) {
    *a='\0';
    strncpy(req->postlist[i].name,post,255);
    strncpy(req->postlist[i].value,a+1,255);
    i++;
  }
  req->postcount=i;
}

///////////////////////////////////////////////////////////////////////////////


int extractreq(http_request *req, char *buffer, int len )
{
	char *path_start, *path_end;
	char *rnrn, *slash;

	//printf("buffer size %d\n",len);
	//#Check Header
	if (!(rnrn=strstr( buffer, "\r\n\r\n"))) return -1;
	int reqsize = (rnrn-buffer)+4;
	//#Get Path
	path_start = buffer+4;
	while (*path_start==' ') path_start++;
	path_end=path_start;
	while (*path_end!=' ') path_end++;
	buf2str( req->path, path_start, path_end-1);
	//mlogf(LOGDEBUG,0, " HTTP PATH = '%s'\n", req->path);
	//#extract filename, and path
	slash = path_start = (char*)&req->path;
	while (*path_start) {
		if (*path_start=='/') slash=path_start;
		else if (*path_start=='?') {
			explode_get(req,path_start+1);
			*path_start='\0';
			break;
		}
		path_start++;
	}
	slash++;
	strncpy( req->file, slash, 100);
	//#Extract headers
	path_start = buffer+4;
	while ( (*path_start!='\r')&&(*path_start!='\n') ) path_start++;
	if (*path_start=='\r') path_start++;
	if (*path_start=='\n') path_start++;
	while ( path_start<rnrn && req->hdrcount<MAXREQHEADERS ) {
		// start = path_start
		//get end of line
		path_end = path_start;
		slash = NULL;
		while ( (*path_end!='\r')&&(*path_end!='\n')&&(*path_end!=0) ) {
			if (*path_end==':') if (!slash) slash = path_end;
			path_end++;
		}
		if (path_end==path_start) break; // end
		char tmp = *path_end;
		*path_end = 0;
		if (slash) {
			// Extract header name: value
			buf2str_n( req->headers[req->hdrcount].name , sizeof(req->headers[0].name), path_start, slash-1);
			buf2str_n( req->headers[req->hdrcount].value, sizeof(req->headers[0].value), slash+1, path_end-1);
			//printf(">> %s\n", path_start);
			//printf("[HEADER] Name: '%s'    Value :'%s'\n", req->headers[req->hdrcount].name, req->headers[req->hdrcount].value);
			//if ( !strcmp(req->headers[req->hdrcount].name,"Authorization") ) 
			req->hdrcount++;
		}
		*path_end = tmp;
		path_start = path_end;
		while ( (*path_start=='\r')||(*path_start=='\n') ) path_start++;
	}

	if ( !memcmp(buffer,"GET ",4) ) {
		//printf("requesttype = GET\n");
		req->type = HTTP_GET;
	}
	else if ( !memcmp(buffer,"HEAD ",5) ) {
		// HEAD tratado como GET
		req->type = HTTP_GET;
	}
	else if ( !memcmp(buffer,"POST",4) ) {
		//printf("requesttype = POST\n");
		req->type = HTTP_POST;
		int i;
		for(i=0; i<req->hdrcount; i++) {
			if ( !strcmp(req->headers[i].name,"Content-Length") ) {
				reqsize += atoi(req->headers[i].value);
				//printf("req size %d\n", reqsize);
				return reqsize;
			}
		}
	}
	return 0;
}




int parse_http_request(int sock, http_request *req )
{
	unsigned char buffer[2048]; // HTTP Header cant be greater than 1k
	int size;
	int totalsize = 0;
	memset(buffer,0,sizeof(buffer));
	memset(req,0, sizeof(http_request));
	size = recv( sock, buffer, sizeof(buffer)-1, MSG_NOSIGNAL); // -1: deixa espaco para o buffer[size]='\0' abaixo
	if (size<10) return 0;
	totalsize += size;
	//printf("** Receiving %d bytes\n%s\n",size,buffer );
	if ( !memcmp(buffer,"GET ",4) || !memcmp(buffer,"HEAD ",5) || !memcmp(buffer,"POST",4) ) {
		buffer[size] = '\0';

		// Get Header
		while ( !strstr((char*)buffer, "\r\n\r\n") ) {
			struct pollfd pfd;
			pfd.fd = sock;
			pfd.events = POLLIN | POLLPRI;
			int retval = poll(&pfd, 1, 5000);
			if ( retval>0 )	{
				if ( pfd.revents & (POLLHUP|POLLNVAL) ) return 0; // Disconnect
				else if ( pfd.revents & (POLLIN|POLLPRI) ) {
					int len = recv(sock, (buffer+size), sizeof(buffer)-1-size, MSG_NOSIGNAL); // -1: deixa espaco para o buffer[size]=0 abaixo
					//printf("** Receiving %d bytes\n",len );
					if (len<=0) return 0;
					size+=len;
					buffer[size]=0;
					totalsize += len;
				}
			}
			else if (retval==0) break;
			else return 0;
		}
		// Received Header
		//mlogf(LOGDEBUG,getdbgflag(DBG_HTTP,0,0)," Received Header >>>\n%s\n<<<\n", buffer);
		int ret = extractreq(req,(char*)buffer,size);
		if (ret==-1) return 0;
		//Get Data
		if (req->type==HTTP_POST) {
			char *rnrn = strstr((char*)buffer,"\r\n\r\n");
			int headerlen = rnrn ? (int)(rnrn-(char*)buffer)+4 : size;
			int firstchunk = 1;
			while (ret>totalsize) {
				//printf("Waiting....\n");
				struct pollfd pfd;
				pfd.fd = sock;
				pfd.events = POLLIN | POLLPRI;
				int retval = poll(&pfd, 1, 5000);
				if ( retval>0 )	{
					if ( pfd.revents & (POLLHUP|POLLNVAL) ) return 0; // Disconnect
					else if ( pfd.revents & (POLLIN|POLLPRI) ) {
						if (size>=sizeof(buffer)) {
							if (firstchunk) {
								dynbuf_write( &req->dbf, buffer+headerlen, size-headerlen);
								firstchunk = 0;
							} else dynbuf_write( &req->dbf, buffer, size);
							size = 0;
						}
						int len = recv(sock, (buffer+size), sizeof(buffer)-size, MSG_NOSIGNAL);
						//printf("** Receiving %d bytes\n",len );
						if (len<=0) return 0;
						size+=len;
						totalsize += len;
					}
				}
				else return 0;
			}
			if (size) {
				if (firstchunk) dynbuf_write( &req->dbf, buffer+headerlen, size-headerlen);
				else dynbuf_write( &req->dbf, buffer, size);
			}
			dynbuf_write( &req->dbf, (unsigned char*)"", 1 );
		}
	}
	else return 0;
	return 1;
}



/// XXX: not thread safe
char channelname[256];
char *getchname(uint16_t caid, uint32_t prov, uint16_t sid )
{
	struct chninfo_data *chn= cfg.chninfo;
	while (chn) {
		if ( (chn->caid==caid)&&(chn->prov==prov)&&(chn->sid==sid) ) return chn->name;
		chn = chn->next;
	}
	// v1.41: fallback prov 0 (wildcard) - cobre canais sem ident conhecido no channelinfo
	chn= cfg.chninfo;
	while (chn) {
		if ( (chn->caid==caid)&&(chn->prov==0)&&(chn->sid==sid) ) return chn->name;
		chn = chn->next;
	}
	sprintf(channelname, "%04X:%06X:%04X", caid, prov, sid );
	return channelname;
}

struct chninfo_data *getchninfo(uint16_t caid, uint32_t prov, uint16_t sid )
{
	struct chninfo_data *chn= cfg.chninfo;
	while (chn) {
		if ( (chn->caid==caid)&&(chn->prov==prov)&&(chn->sid==sid) ) return chn;
		chn = chn->next;
	}
	return NULL;;
}

int total_profiles()
{
	int count=0;
	struct cardserver_data *cs = cfg.cardserver;
	while(cs) {
		// perfis internos nao aparecem na lista (DEFAULT e o emulador BISS)
		if ( strcmp(cs->name,"DEFAULT") && strcmp(cs->name,"BISS Emu") ) count++;
		cs = cs->next;
	}
	return count;
}	



int total_servers()
{
	int nb=0;
	struct server_data *srv=cfg.server;
	while (srv) {
		nb++;
		srv=srv->next;
	}
	return nb;
}

int total_cs_clients(uint8_t type)
{
	int nb=0;
	struct cardserver_data *cs=cfg.cardserver;
	while (cs) {
		struct cs_client_data *cli=cs->newcamd.client;
		while (cli) {
			if (cli->type==type) nb++;
			cli=cli->next;
		}
		cs=cs->next;
	}
	return nb;
}

#ifdef CCCAM_SRV
int total_cc_clients()
{
	int nb=0;
	struct cccam_server_data *ccsrv=cfg.cccam.server;
	while (ccsrv) {
		struct cc_client_data *cli=ccsrv->client;
		while (cli) { nb++; cli=cli->next; }
		ccsrv=ccsrv->next;
	}
	return nb;
}
int connected_cc_clients()
{
	int nb=0;
	struct cccam_server_data *ccsrv=cfg.cccam.server;
	while (ccsrv) {
		struct cc_client_data *cli=ccsrv->client;
		while (cli) { if (cli->connection.status>0) nb++; cli=cli->next; }
		ccsrv=ccsrv->next;
	}
	return nb;
}
#endif

#ifdef MGCAMD_SRV
int total_mg_clients()
{
	int nb=0;
	struct mgcamdserver_data *mgsrv=cfg.mgcamd.server;
	while (mgsrv) {
		struct mg_client_data *cli=mgsrv->client;
		while (cli) { nb++; cli=cli->next; }
		mgsrv=mgsrv->next;
	}
	return nb;
}
int connected_mg_clients()
{
	int nb=0;
	struct mgcamdserver_data *mgsrv=cfg.mgcamd.server;
	while (mgsrv) {
		struct mg_client_data *cli=mgsrv->client;
		while (cli) { if (cli->connection.status>0) nb++; cli=cli->next; }
		mgsrv=mgsrv->next;
	}
	return nb;
}
#endif

#ifdef CACHEEX
int total_cacheex_servers()
{
	int nb=0;
	struct server_data *srv=cfg.cacheexserver;
	while (srv) {
		if (!(srv->flags&FLAG_DELETE)) if (srv->cacheex_mode) nb++;
		srv=srv->next;
	}
	struct cccam_server_data *cccam=cfg.cccam.server;
	while (cccam) {
		struct cc_client_data *cli=cccam->cacheexclient;
		while (cli) {
			if (cli->cacheex_mode) nb++;
			cli=cli->next;
		}
		cccam=cccam->next;
	}
	return nb;
}
#endif

int connected_all_clients()
{
	int nb=0;
	struct cardserver_data *cs=cfg.cardserver;
	while (cs) {
		struct cs_client_data *cli=cs->newcamd.client;
		while (cli) {
			if (cli->connection.status>0) nb++;
			cli=cli->next;
		}
		cs=cs->next;
	}
#ifdef CCCAM_SRV
	nb += connected_cc_clients();
#endif
#ifdef MGCAMD_SRV
	nb += connected_mg_clients();
#endif
	return nb;
}

struct server_data *getserverbyid(uint32_t id)
{
	struct server_data *srv=cfg.server;
	while (srv) {
		if (srv->id==id) return srv;
		srv=srv->next;
	}
	return NULL;
}

void cache_peers( struct cacheserver_data *cache, int *total, int *active )
{
	*total = 0;
	*active = 0;
	if (!cache) return; // v1.70.15: sem cache server configurado -> Monitoring crashava (NULL)
	struct cachepeer_data *peer = cache->peer;
	while (peer) {
		(*total)++;
		if ( peer->ping>0 ) (*active)++;
		peer=peer->next;
	}
}

void total_cache_peers( int *total, int *active )
{
	*total = 0;
	*active = 0;
	struct cacheserver_data *cache = cfg.cache.server;
	while (cache) {
		struct cachepeer_data *peer = cache->peer;
		while (peer) {
			(*total)++;
			if ( peer->ping>0 ) (*active)++;
			peer=peer->next;
		}
		cache = cache->next;
	}
}

///////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////

//color: #000000; background-color: #FFFFFF;
// v1.45: helpers globais (restaurados)
char *xmlescape( char *str )
{
// "   &quot;
// '   &apos;
// <   &lt;
// >   &gt;
// &   &amp;
	char exml[5000];
	char *src = str;
	char *dest = exml;
	while (*src) {
		switch (*src) {
			case '&':
				memcpy(dest,"&amp;", 5);
				dest +=5;
				break;
			case '<':
				memcpy(dest,"&lt;", 4);
				dest +=4;
				break;
			case '>':
				memcpy(dest,"&gt;", 4);
				dest +=4;
				break;
			case '"':
				memcpy(dest,"&quot;", 6);
				dest +=6;
				break;
			case '\'':
				memcpy(dest,"&apos;", 6);
				dest +=6;
				break;
			default:
				*dest = *src;
				dest++;
		}
		src++;
	}
	*dest = 0;
	strcpy( str, exml);
	return str;
}

#if defined(CAMD35_SRV) || defined(CS378X_SRV)
// v1.52 FASE 2: contagem generica de clientes camd35/cs378x
static int total_c35_list(struct camd35_server_data *srvlist)
{
	int nb=0;
	while (srvlist) {
		struct camd35_client_data *cli=srvlist->client;
		struct camd35_client_data *cx=srvlist->cacheexclient;
		if (!cli && cx) { cli = cx; cx = NULL; }
		while (cli) { nb++; cli=cli->next; if (!cli) { cli = cx; cx = NULL; } }
		srvlist=srvlist->next;
	}
	return nb;
}
#endif

#ifdef CAMD35_SRV
int total_c35_clients()
{
	return total_c35_list(cfg.camd35.server);
}
#endif

#ifdef CS378X_SRV
int total_cs378x_nb()
{
	return total_c35_list(cfg.cs378x.server);
}
#endif

// v1.45: estado dos ultimos decodes (paginas cs378x/camd35)
char* str_laststatus[] = { "NOK", "OK", "BISS EMU" };
// v1.45: getters dos clientes cs378x/camd35 (definidos em srv-cs378x.c/srv-camd35.c)
struct camd35_client_data *getcs378xclientbyid(uint32_t id);
struct camd35_client_data *getcamd35clientbyid(uint32_t id);

char http_replyok[] = "HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nCache-Control: no-cache, no-store, must-revalidate\r\nConnection: close\r\n\r\n";


char http_html[] = "<HTML>\n";

char http_head[] = "<HEAD>\n<meta http-equiv=\"Cache-Control\" content=\"no-cache, no-store, must-revalidate\">\n<meta http-equiv=\"Pragma\" content=\"no-cache\">\n<meta http-equiv=\"Expires\" content=\"0\">\n";
char http_head_[] = "</HEAD>\n";

char http_body[] = "<BODY>\n";

char html_title[] = "<title>%s - %s</title>\n";

char http_link[] = "<meta http-equiv=\"Content-type\" content=\"text/html; charset=utf-8\"/>\n";

char http_style[] = "<link rel=\"stylesheet\" href=\"style.css?v=1700\" type=\"text/css\" />\n";

char http_javascript[] = "<script src=\"/customjs.js?v=1700\"></script>\n";

#define PAGE_HOME      1
#define PAGE_SERVERS   2
#define PAGE_CACHE     3
#define PAGE_PROFILES  4
#define PAGE_NEWCAMD   5
#define PAGE_CCCAM     6
#define PAGE_MGCAMD    8
#define PAGE_EDITOR    9
#define PAGE_RESTART   10
#define PAGE_CACHEEX   11
#define PAGE_CAMD35    12
#define PAGE_CS378X    13

#define PAGE_DEBUG     14
#define PAGE_IPTABLES  16
#define PAGE_CONFIGURATIONS 17
#define PAGE_PACKAGES  18
#define PAGE_WATCHDOG  19
#define PAGE_CHANHEALTH 20


char *yesno( int a )
{
	static char yes[] ="YES";
	static char no[] ="NO";
	if (a) return yes; else return no;
}

int unreadsms()
{
	int nb = 0;
	struct cacheserver_data *cache = cfg.cache.server;
	while (cache) {
		struct cachepeer_data *peer = cache->peer;
		while (peer) {
			if ( (peer->sms)&&(peer->sms->status==0) ) nb++;
			peer = peer->next;
		}
		cache = cache->next;
	}
	return nb;
}		

void tcp_write_menu(struct tcp_buffer_data *tcpbuf, int sock, int selected)
{
	char *cNormal = "<li><a class='mbtn' href='%s'>%s</a></li>";
	char *cSelected = "<li><a class='mbtn on' href='%s'>%s</a></li>";
	char *cDisabled = "<li><a class='mbtn off' href='%s'>%s</a></li>";
	char *class;
	char buf[512];
	char label[128];

	tcp_writestr(tcpbuf, sock, "<div class=menu>"
		"<div class='brandtop'><svg width='36' height='36' viewBox='0 0 36 36' aria-hidden='true'><rect width='36' height='36' rx='11' fill='#27282A'/><path d='M9.5 25V11.5l8.5 8.5 8.5-8.5V25' fill='none' stroke='#5EEAD4' stroke-width='2.8' stroke-linecap='round' stroke-linejoin='round'/></svg>"
		"<span><span class='bt-name'>MultiCS</span><span class='bt-ver'>r"REVISION_STR" &middot; v"VERSION_STR"</span></span></div>"
		"<ul>" );
	// Dashboard
	if (selected==PAGE_HOME) class = cSelected; else class = cNormal;
	sprintf( buf, class, "/dashboard", "Dashboard"); tcp_writestr(tcpbuf, sock, buf);

	// Servers
	if ( !cfg.http.show.noservers ) {
		if (cfg.server!=NULL) {
			if (selected==PAGE_SERVERS) class = cSelected; else class = cNormal;
		} else class = cDisabled;
		sprintf( label, "Servers <span class='badge-count'> %d </span>", total_servers());
		sprintf( buf, class, "/servers", label); tcp_writestr(tcpbuf, sock, buf);
	}
	// Chanhealth (v1.70.28): saude por canal + auto-deteccao de porta envenenada
	if (selected==PAGE_CHANHEALTH) class = cSelected; else class = cNormal;
	sprintf( buf, class, "/chanhealth", "Channel Health"); tcp_writestr(tcpbuf, sock, buf);
	// Clientes (dropdown com os 7 protocolos - v1.51)
	{
		int isclient = (selected==PAGE_NEWCAMD)||(selected==PAGE_CCCAM)||(selected==PAGE_MGCAMD)
			||(selected==PAGE_CS378X)||(selected==PAGE_CAMD35)||(selected==PAGE_CACHE)||(selected==PAGE_CACHEEX);
		char *c = isclient ? "on" : "";
		tcp_writestr(tcpbuf, sock, "<li class='dropdown' id='clientdrop'><a class='mbtn");
		tcp_writestr(tcpbuf, sock, c);
		tcp_writestr(tcpbuf, sock, "' href='#' onclick='toggleClientMenu();return false;'>Clients &#9662;</a><ul class='submenu' id='clientsub'");
		tcp_writestr(tcpbuf, sock, isclient ? " style='display:block'>" : ">");
		// Newcamd
		if ( !cfg.http.show.nonewcamd ) {
			char *sc = (selected==PAGE_NEWCAMD) ? " on" : "";
			sprintf( buf, "<li><a class='mbtn%s' href='/newcamd'>Newcamd <span class='badge-count'> %d </span></a></li>", sc, total_cs_clients(TYPE_NEWCAMD));
			tcp_writestr(tcpbuf, sock, buf);
		}
#ifdef MGCAMD_SRV
		{
			char *sc = (selected==PAGE_MGCAMD) ? " on" : "";
			sprintf( buf, "<li><a class='mbtn%s' href='/mgcamd'>Mgcamd <span class='badge-count'> %d </span></a></li>", sc, total_mg_clients());
			tcp_writestr(tcpbuf, sock, buf);
		}
#endif
#ifdef CCCAM_SRV
		{
			char *sc = (selected==PAGE_CCCAM) ? " on" : "";
			sprintf( buf, "<li><a class='mbtn%s' href='/cccam'>CCcam <span class='badge-count'> %d </span></a></li>", sc, total_cc_clients());
			tcp_writestr(tcpbuf, sock, buf);
		}
#endif
#ifdef CS378X_SRV
		{
			char *sc = (selected==PAGE_CS378X) ? " on" : "";
			sprintf( buf, "<li><a class='mbtn%s' href='/cs378x'>Cs378x <span class='badge-count'> %d </span></a></li>", sc, total_cs378x_nb());
			tcp_writestr(tcpbuf, sock, buf);
		}
#endif
		{
			char *sc = (selected==PAGE_CAMD35) ? " on" : "";
			sprintf( buf, "<li><a class='mbtn%s' href='/camd35'>Camd35 <span class='badge-count'> %d </span></a></li>", sc, total_c35_clients());
			tcp_writestr(tcpbuf, sock, buf);
		}
		if ( !cfg.http.show.nocache ) {
			char *sc = (selected==PAGE_CACHE) ? " on" : "";
			sprintf( buf, "<li><a class='mbtn%s' href='/cache'>Cache <span class='badge-count'> %d </span></a></li>", sc, cfg.cache.totalservers);
			tcp_writestr(tcpbuf, sock, buf);
		}
#ifdef CACHEEX
		{
			char *sc = (selected==PAGE_CACHEEX) ? " on" : "";
			sprintf( buf, "<li><a class='mbtn%s' href='/cacheex'>CacheEX <span class='badge-count'> %d </span></a></li>", sc, total_cacheex_servers());
			tcp_writestr(tcpbuf, sock, buf);
		}
#endif
		tcp_writestr(tcpbuf, sock, "</ul></li>");
	}

	// Profiles (inclui Packages - v1.51)
	if (!cfg.http.show.noprofiles) {
		if (cfg.cardserver!=NULL) {
			if (selected==PAGE_PROFILES) class = cSelected; else class = cNormal;
		} else class = cDisabled;
		sprintf( label, "Profiles <span class='badge-count'> %d </span>", cfg.totalprofiles);
		sprintf( buf, class, "/profiles", label); tcp_writestr(tcpbuf, sock, buf);
	}
	// Vigia (reputacao das fontes + cycle engine + monitorizacao total - v1.51)
	{
		if (selected==PAGE_WATCHDOG) class = cSelected; else class = cNormal;
	 sprintf( buf, class, "/watchdog", "Monitoring"); tcp_writestr(tcpbuf, sock, buf);
	}
	// Configurations (Iptables + Edit Config)
	{
		if (selected==PAGE_CONFIGURATIONS) class = cSelected; else class = cNormal;
		sprintf( buf, class, "/configurations", "Settings"); tcp_writestr(tcpbuf, sock, buf);
	}
	// grupo lateral direito: Restart | tema | Logout (template do logout-btn)
	tcp_writestr(tcpbuf, sock, "<li class='menu-right'>");
	if (!cfg.http.show.norestart)
		tcp_writestr(tcpbuf, sock, "<a class='logout-btn' href='/restart'>Restart</a>");
	tcp_writestr(tcpbuf, sock, "<button id='themeToggle' class='logout-btn' onclick='toggleTheme()'>Theme</button>");
	tcp_writestr(tcpbuf, sock, "<a class='logout-btn' href='/login?action=logout'>Logout</a>");
	tcp_writestr(tcpbuf, sock, "</li>");
	tcp_writestr(tcpbuf, sock, "</ul>");
	tcp_writestr(tcpbuf, sock, "<div class='brand-line'><span class='brand'>MultiCS r"REVISION_STR"</span> <span class='brand-by'>by Sharillas</span></div></div>\n");

	//
	if ( (selected!=PAGE_RESTART)&&(selected!=PAGE_EDITOR)&&(selected!=PAGE_CONFIGURATIONS) ) {
		tcp_writestr(tcpbuf, sock, "<div class='toolbar pollctl'><span class='toolbar-label'>Polling</span>"
		"<button type='button' id='pl_dec' class='pbtn' onclick='mcsPollStep(-1)' title='Decrease interval' aria-label='Decrease interval'>&minus;</button>"
		"<input id='pl_val' class='pollval' type='text' readonly size='3' aria-label='Polling interval in seconds' value='");
		sprintf( buf, "%d", cfg.http.autorefresh>0 ? cfg.http.autorefresh : 5);
		tcp_writestr(tcpbuf, sock, buf);
		tcp_writestr(tcpbuf, sock, "'><span class='toolbar-label'>s</span>"
		"<button type='button' id='pl_inc' class='pbtn' onclick='mcsPollStep(1)' title='Increase interval' aria-label='Increase interval'>+</button>"
		"<button type='button' id='pl_pause' class='pbtn pbtn-wide' aria-pressed='false' onclick='mcsPollToggle()'>Pause polling</button>"
		"<span id=ar_val class='toolbar-badge'>");
		if (cfg.http.autorefresh>0) { sprintf( buf, "Live %ds", cfg.http.autorefresh); tcp_writestr(tcpbuf, sock, buf); }
		else tcp_writestr(tcpbuf, sock, "Paused");
		tcp_writestr(tcpbuf, sock, "</span></div>\n");
	}
}




void tcp_writeecmdata(struct tcp_buffer_data *tcpbuf, int sock, int ecmok, int ecmnb)
{
	char http_buf[2048];
	if (ecmnb) {
		int n;
		if (ecmnb>9999999) n = (ecmok*10)/(ecmnb/10); else n = (ecmok*100)/ecmnb;
		sprintf( http_buf, "<td>%d<span style=\"float: right;\">%d%%</span></td>", ecmok, n );
	}
	else
		sprintf( http_buf, "<td><span style=\"float: right;\">0%%</span></td>" );
	tcp_write(tcpbuf, sock, http_buf, strlen(http_buf) );
}

static void getstatcell_core(int ecmok, int ecmnb, char *dest, int withcount)
{
	if (ecmnb) {
		int n;
		if (ecmnb>9999999) n = (ecmok*10)/(ecmnb/10); else n = (ecmok*100)/ecmnb;
		const char *cls = n>=90?"g":(n>=60?"a":"r");
		if (withcount)
			sprintf( dest, "%d / %d <span class='bar' title='%d de %d'><span class='barfill %s' style='width:%d%%'></span></span><span class='pct'>%d%%</span>", ecmok, ecmnb, ecmok, ecmnb, cls, n>100?100:n, n );
		else
			sprintf( dest, "<span class='bar' title='%d de %d'><span class='barfill %s' style='width:%d%%'></span></span><span class='pct'>%d%%</span>", ecmok, ecmnb, cls, n>100?100:n, n );
	}
	else {
		if (withcount) sprintf( dest, "0 / 0 <span class='bar'><span class='barfill g' style='width:0%%'></span></span><span class='pct'>0%%</span>" );
		else sprintf( dest, "<span class='bar' title='no traffic'><span class='barfill g' style='width:0%%'></span></span><span class='pct'>0%%</span>" );
	}
}

void getstatcell(int ecmok, int ecmnb, char *dest)
{
	getstatcell_core(ecmok, ecmnb, dest, 0);
}

void getstatcell2(int ecmok, int ecmnb, char *dest)
{
	getstatcell_core(ecmok, ecmnb, dest, 1);
}

#include <sys/stat.h>
#include <sys/statvfs.h>

void http_send_file(int sock, http_request *req, char *type, char *fname)
{
	struct tcp_buffer_data tcpbuf;
	tcp_init(&tcpbuf);

	struct stat fstat;
	int fstatres=stat( fname, &fstat );	
	if ( fstatres<0 ) {
		mlogf(LOGERROR,DBG_HTTP," http: file %s not found\n",fname);
		// Not found
	}
	else {
		mlogf(LOGTRACE,DBG_HTTP," http: file %s size: %lld bytes\n",fname,(long long) fstat.st_size);
		FILE *fd = fopen( fname, "r");
		if (fd==NULL) {
			mlogf(LOGERROR,DBG_HTTP," http: could not open file %s for reading\n",fname);
			// ERROR
		}
		else {
			char buf[1024];
			sprintf( buf, "HTTP/1.1 200 OK\r\nContent-Type: %s\r\nContent-Length: %d\r\nConnection: close\r\n\r\n", type, (int)fstat.st_size);
			mlogf(LOGTRACE,DBG_HTTP, " http: send headers: %s\n", buf);
			tcp_write(&tcpbuf, sock, buf, strlen(buf) );
			buf[0]=0;
			while (!feof(fd)) {
				int result = fread (buf,1, sizeof(buf),fd);
				if (result>0) {
					buf[result]=0;
					mlogf(LOGTRACE,DBG_HTTP," http: send %d bytes from file %s: %s \n",result,fname,buf);
					tcp_write(&tcpbuf, sock, (char*)buf, result );
				}
			}
			fclose(fd);
		}
	}
	tcp_flush(&tcpbuf, sock);
}


void http_send_answer(int sock, http_request *req, char *type, char *buf, int size)
{
	char http_buf[2048];
	struct tcp_buffer_data tcpbuf;
	tcp_init(&tcpbuf);
	sprintf( http_buf, "HTTP/1.1 200 OK\r\nContent-Type: %s\r\nContent-Length: %d\r\nCache-Control: no-cache, no-store, must-revalidate\r\nConnection: close\r\n\r\n", type, size);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	tcp_write(&tcpbuf, sock, (char*)buf, size );
	tcp_flush(&tcpbuf, sock);
}

void http_send_image(int sock, http_request *req, unsigned char *buf, int size, char *type)
{
	char http_buf[2048];
	struct tcp_buffer_data tcpbuf;
	tcp_init(&tcpbuf);
	sprintf( http_buf, "HTTP/1.1 200 OK\r\nAccept-Ranges: bytes\r\nCache-Control: private, max-age=86400\r\nContent-Length: %d\r\nConnection: close\r\nContent-Type: image/%s\r\n\r\n", size, type);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	tcp_write(&tcpbuf, sock, (char*)buf, size );
	tcp_flush(&tcpbuf, sock);
}

// v1.70.0: favicon (mesmo logo do menu) e 404 - antes o servidor fechava a ligacao sem responder
// (browser: net::ERR_EMPTY_RESPONSE em /favicon.ico)
static const char http_favicon_svg[] = "<svg xmlns='http://www.w3.org/2000/svg' width='36' height='36' viewBox='0 0 36 36'><rect width='36' height='36' rx='11' fill='#27282A'/><path d='M9.5 25V11.5l8.5 8.5 8.5-8.5V25' fill='none' stroke='#5EEAD4' stroke-width='2.8' stroke-linecap='round' stroke-linejoin='round'/></svg>";

void http_send_notfound(int sock)
{
	char hdr[256];
	char body[] = "404 Not Found";
	struct tcp_buffer_data tcpbuf;
	tcp_init(&tcpbuf);
	sprintf( hdr, "HTTP/1.1 404 Not Found\r\nContent-Type: text/plain\r\nContent-Length: %d\r\nCache-Control: no-cache\r\nConnection: close\r\n\r\n", (int)strlen(body));
	tcp_write(&tcpbuf, sock, hdr, strlen(hdr) );
	tcp_write(&tcpbuf, sock, body, strlen(body) );
	tcp_flush(&tcpbuf, sock);
}

void http_send_xml(int sock, http_request *req, char *buf, int size)
{
	char http_buf[2048];
	struct tcp_buffer_data tcpbuf;
	tcp_init(&tcpbuf);
	sprintf( http_buf, "HTTP/1.1 200 OK\r\nContent-Length: %d\r\nAccept-Ranges: bytes\r\nConnection: close\r\nContent-Type: application/xml\r\n\r\n", size);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	tcp_write(&tcpbuf, sock, (char*)buf, size );
	tcp_flush(&tcpbuf, sock);
}


void http_send_ok(int sock)
{
	char http_buf[100];
	struct tcp_buffer_data tcpbuf;
	tcp_init(&tcpbuf);
	sprintf( http_buf, "HTTP/1.1 200 OK\r\n\r\n");
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	tcp_flush(&tcpbuf, sock);
}


void http_send_text(int sock, char *buf)
{
	int size = strlen(buf);
	struct tcp_buffer_data tcpbuf;
	tcp_init(&tcpbuf);
	char http_buf[100];
	sprintf( http_buf, "HTTP/1.1 200 OK\r\nContent-Length: %d\r\nConnection: close\r\n\r\n",size);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	tcp_write(&tcpbuf, sock, (char*)buf, size );
	tcp_flush(&tcpbuf, sock);
}




void http_send_ecmstatus(struct tcp_buffer_data *tcpbuf, int sock, ECM_DATA *ecm)
{
	char http_buf[4*MAX_ECM_SIZE]; // v1.70.26: dump de ECM grande (ecmlen ate MAX_ECM_SIZE) nao cabia em 2048
	tcp_writestr(tcpbuf, sock, "<table class=\"infotable\"><tbody>\n" );
	snprintf( http_buf, sizeof(http_buf),"<tr><th>Current Ecm Request</th></tr>\n");
	tcp_write(tcpbuf, sock, http_buf, strlen(http_buf) );
	// Status Msg
	if (ecm->statusmsg) {
		if (ecm->nokbiss) sprintf( http_buf,"<tr><td class=nok-yellow>%s</td></tr>", ecm->statusmsg);
		else sprintf( http_buf,"<tr><td>%s</td></tr>", ecm->statusmsg);
		tcp_write(tcpbuf, sock, http_buf, strlen(http_buf) );
	}
	// Channel name
	snprintf( http_buf, sizeof(http_buf),"<tr><td>Channel  %s</td></tr>\n", getchname(ecm->caid, ecm->provid, ecm->sid) );
	tcp_write(tcpbuf, sock, http_buf, strlen(http_buf) );
	// ECM
	snprintf( http_buf, sizeof(http_buf),"<tr><td>ECM(%d): ", ecm->ecmlen); tcp_write(tcpbuf, sock, http_buf, strlen(http_buf) );
	array2hex( ecm->ecm, http_buf, ecm->ecmlen );	tcp_write(tcpbuf, sock, http_buf, strlen(http_buf) );
	sprintf( http_buf,"</td></tr>\n");
	// Last DCW
#ifdef CHECK_NEXTDCW
	if ( ecm->lastdecode.ecm && (ecm->lastdecode.counter>0) ) {
		snprintf( http_buf, sizeof(http_buf),"<tr><td>Previous CW: "); tcp_write(tcpbuf, sock, http_buf, strlen(http_buf) );
		array2hex( ecm->lastdecode.dcw, http_buf, 16 ); tcp_write(tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_writestr(tcpbuf, sock, "</td></tr>\n");
		if ((ecm->lastdecode.cwcycle&0xFE)=='0') sprintf( http_buf,"<tr><td>Next Cycle = CW%c</td></tr>\n", ecm->lastdecode.cwcycle);
		tcp_write(tcpbuf, sock, http_buf, strlen(http_buf) );
		if (ecm->lastdecode.error) {
			snprintf( http_buf, sizeof(http_buf),"<tr><td>Errors = %d</td></tr>\n", ecm->lastdecode.error);
			tcp_write(tcpbuf, sock, http_buf, strlen(http_buf) );
		}
		snprintf( http_buf, sizeof(http_buf),"<tr><td>Total Cycles = %d</td></tr>\n<tr><td>ECM Interval = %ds</td></tr>\n", ecm->lastdecode.counter, ecm->lastdecode.dcwchangetime/1000);
		tcp_write(tcpbuf, sock, http_buf, strlen(http_buf) );
	}
#endif
	// Servers
	if (ecm->server[0].srvid) {
		sprintf( http_buf, "<tr><td><table class='infotable'><tbody><tr><th width='30px'>ID</th><th width='250px'>Server</th><th width='50px'>Status</th><th width='70px'>Start time</th><th width='70px'>End time</th><th width='90px'>Elapsed time</th><th>CW</th></tr></tbody>");
		tcp_write(tcpbuf, sock, http_buf, strlen(http_buf) );
		int i;
		for(i=0; i<20; i++) {
			if (!ecm->server[i].srvid) break;
			char* str_srvstatus[] = { "WAIT", "OK", "NOK", "BUSY" };
			struct server_data *srv = getsrvbyid(ecm->server[i].srvid);
			if (srv) {
				snprintf( http_buf, sizeof(http_buf),"<tr><td>%d</td><td>%s:%d</td><td>%s</td><td>%dms</td>", i+1, srv->host->name, srv->port, str_srvstatus[ecm->server[i].flag], ecm->server[i].sendtime - ecm->recvtime );
				tcp_write(tcpbuf, sock, http_buf, strlen(http_buf) );
				// Recv Time
				if (ecm->server[i].statustime>ecm->server[i].sendtime)
					sprintf( http_buf,"<td>%dms</td><td>%dms</td>", ecm->server[i].statustime - ecm->recvtime, ecm->server[i].statustime-ecm->server[i].sendtime );
				else
					sprintf( http_buf,"<td>--</td><td>--</td>");
				tcp_write(tcpbuf, sock, http_buf, strlen(http_buf) );
				// DCW
				if (ecm->server[i].flag==ECM_SRV_REPLY_GOOD) {
					sprintf( http_buf,"<td>"); tcp_write(tcpbuf, sock, http_buf, strlen(http_buf) );
					array2hex( ecm->server[i].dcw, http_buf, 16 );	tcp_write(tcpbuf, sock, http_buf, strlen(http_buf) );
					sprintf( http_buf,"</td>"); tcp_write(tcpbuf, sock, http_buf, strlen(http_buf) );
				}
				else {
					sprintf( http_buf,"<td>--</td>");
					tcp_write(tcpbuf, sock, http_buf, strlen(http_buf) );
				}
				sprintf( http_buf,"</tr>");
				tcp_write(tcpbuf, sock, http_buf, strlen(http_buf) );
			}
		}
		tcp_writestr(tcpbuf, sock, "</tbody></table></td></tr>\n" );
	}
	// End of table
	tcp_writestr(tcpbuf, sock, "</tbody></table><br>\n");
}



void flagdebugvalue( char *str )
{
	uint32_t i,j,k;
	i = (flagdebug>>24);
	j = (flagdebug>>16)&0xff;
	k = flagdebug&0xffff;
	strcpy( str, "UNKNOWN");
	switch (i) {
		case DBG_ALL:
			strcpy( str, "ALL");
			break;
		case DBG_NEWCAMD:
			if (!j) strcpy( str, "PROFILES");
			else {
				struct cardserver_data *cs = getcsbyid(j);
				if (cs) {
					if (!k) sprintf( str, "[%s]", cs->name);
					else {
						struct cs_client_data *cli = getnewcamdclientbyid(k);
						if (cli) sprintf( str, "[%s] Newcamd Client '%s'", cs->name, cli->user);
						else sprintf( str, "[%s] Unknown Newcamd Client ID=%d", cs->name, k);
					}
				} else sprintf( str, "Unknown Profile ID=%d", j);
			}
			break;
		case DBG_CCCAM:
			if (!j) strcpy( str, "CCCAM");
			else {
				struct cccam_server_data *cc = getcccamserverbyid(j);
				if (cc) {
					if (!k) sprintf( str, "CCcam%d [%d]", cc->id, cc->port);
					else {
						struct cc_client_data *cli = getcccamclientbyid(k);
						if (cli) sprintf( str, "CCcam%d - Client '%s'", cc->id, cli->user);
						else sprintf( str, "CCcam%d - Unknown Client ID=%d", cc->id, k);
					}
				} else sprintf( str, "Unknown CCcam Server ID=%d", j);
			}
			break;
		case DBG_SERVER:
			if (!k) strcpy( str, "SERVERS");
			else {
				struct server_data *srv = getsrvbyid(k);
				if (srv) 
					sprintf( str, "Server (%s:%d)", srv->host->name, srv->port);
				else sprintf( str, "Unknown Server ID=%d", k);
			}
			break;
		case DBG_MGCAMD:
			if (!k) strcpy( str, "MGCAMD");
			else {
				struct mg_client_data *cli = getmgcamdclientbyid(k);
				if (cli)
					sprintf( str, "Mgcamd Client (%s)", cli->user);
				else sprintf( str, "Unknown Mgcamd Client ID=%d", k);
			}
			break;
		case DBG_ERROR:
			strcpy( str, "ERROR");
			break;

	}
}


void http_send_index(int sock, http_request *req)
{
	char http_buf[2048];
	struct tcp_buffer_data tcpbuf;

	// Action
	char *str_action = isset_get( req, "action");
	int get_action = 0;
	if (str_action) {
		if (!strcmp(str_action,"div")) get_action = 1;
		else if (!strcmp(str_action,"row")) get_action = 2;
		else str_action = NULL;
	}
	if (!str_action) str_action = "page";
	//
	tcp_init(&tcpbuf);
	tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok) );
	if (get_action==0) {
		tcp_write(&tcpbuf, sock, http_html, strlen(http_html) );
		tcp_write(&tcpbuf, sock, http_head, strlen(http_head) );
		sprintf( http_buf, html_title, cfg.http.title, "Dashboard"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_write(&tcpbuf, sock, http_link, strlen(http_link) );
		tcp_write(&tcpbuf, sock, http_style, strlen(http_style) );
		// JS
        tcp_write(&tcpbuf, sock, http_javascript, strlen(http_javascript) );
        tcp_writestr(&tcpbuf, sock, "\n<script type='text/javascript'>");
		// ACTIONS REQUEST
		tcp_writestr(&tcpbuf, sock, "\nfunction imgrequest( url, el )\n{\n	var httpRequest;\n	try { httpRequest = new XMLHttpRequest(); }\n	catch (trymicrosoft) { try { httpRequest = new ActiveXObject('Msxml2.XMLHTTP'); } catch (oldermicrosoft) { try { httpRequest = new ActiveXObject('Microsoft.XMLHTTP'); } catch(failed) { httpRequest = false; } } }\n	if (!httpRequest) { alert('Your browser does not support Ajax.'); return false; }\n	if ( typeof(el)!='undefined' ) {\n		el.onclick = null;\n		el.style.opacity = '0.7';\n		httpRequest.onreadystatechange = function()\n		{\n			if (httpRequest.readyState == 4) if (httpRequest.status == 200) el.style.opacity = '0.3';\n		}\n	}\n	httpRequest.open('GET', url, true);\n	httpRequest.send(null);\n}\n");
		// UPD DIV
		char url[256];
		sprintf( url, "/?action=div");
		sprintf( http_buf, HTTP_UPDATE_DIV, cfg.http.autorefresh*1000, url);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		//
		tcp_writestr(&tcpbuf, sock, "\nfunction start()\n{\n	 setautorefresh(autorefresh);\n}");
		tcp_writestr(&tcpbuf, sock, "\n</script>\n");
		tcp_write(&tcpbuf, sock, http_head_, strlen(http_head_) );
		tcp_writestr(&tcpbuf, sock, "<body onload=\"start();\">");
		tcp_write_menu(&tcpbuf, sock,PAGE_HOME);
		// DIV
		tcp_writestr(&tcpbuf, sock, "<div id='mainDiv'>");
	}

	unsigned int d= GetTickCount()/1000;

	// === hero band (v1.70.0 F3) ===
	{
		int hs_total = 0, hs_on = 0, hs_clients = connected_all_clients();
		int hs_tot = 0, hs_ok = 0, hs_okpct = -1, hs_ram = -1;
		struct server_data *hs = cfg.server;
		struct cardserver_data *hc = cfg.cardserver;
		const char *hs_cls = "";
		char hs_txt[96];
		char hs_up[64];
		char hs_buf[2048];
		while (hs) { if (!IS_DISABLED(hs->flags)) { hs_total++; if (hs->connection.status>0) hs_on++; } hs = hs->next; }
		while (hc) { hs_tot += hc->ecmaccepted + hc->ecmdenied; hs_ok += hc->ecmok; hc = hc->next; }
		if (hs_tot>0) hs_okpct = (int)((long long)hs_ok*100/hs_tot);
		{
			FILE *hf = fopen("/proc/meminfo","r");
			if (hf) {
				char hl[256];
				long mt = 0, mf = 0, ma = 0;
				while (fgets(hl,sizeof(hl),hf)) {
					if (!strncmp(hl,"MemTotal:",9)) mt = atol(hl+9);
					else if (!strncmp(hl,"MemFree:",8)) mf = atol(hl+8);
					else if (!strncmp(hl,"MemAvailable:",13)) ma = atol(hl+13);
				}
				fclose(hf);
				if (mt>0) {
					long used = (ma>0 && ma<mt) ? (mt-ma) : (mt-mf);
					hs_ram = (int)(used*100/mt);
					if (hs_ram<0) hs_ram = 0;
					if (hs_ram>100) hs_ram = 100;
				}
			}
		}
		if (hs_total==0) { hs_cls = " warn"; strcpy(hs_txt, "No servers configured"); }
		else if (hs_on==hs_total) { hs_cls = ""; strcpy(hs_txt, "All servers connected"); }
		else if (hs_on==0) { hs_cls = " bad"; strcpy(hs_txt, "No server connected"); }
		else { hs_cls = " warn"; sprintf(hs_txt, "%d of %d servers connected", hs_on, hs_total); }
		if (d >= 86400) sprintf(hs_up, "%dd %02dh %02dm", (int)(d/86400), (int)((d/3600)%24), (int)((d/60)%60));
		else sprintf(hs_up, "%02dh %02dm %02ds", (int)(d/3600), (int)((d/60)%60), (int)(d%60));
		sprintf( hs_buf, "<div class='hero'><div class='hero-state%s'><i></i>%s</div>"
			"<div class='hero-top'><div><h2 class='hero-h'>Dashboard</h2><p class='hero-sub'>MultiCS r"REVISION_STR" v"VERSION_STR", running for %s.</p></div>"
			"<div class='hero-act'><a class='hbtn hp' href='/servers'>Open servers</a><a class='hbtn' href='/watchdog'>Open monitoring</a></div></div>"
			"<div class='hero-grid'><div class='hero-big'><div class='hero-num'>%d<small> / %d</small></div><div class='hero-cap'>servers connected</div></div>"
			"<div class='hero-kpis'>",
			hs_cls, hs_txt, hs_up, hs_on, hs_total);
		tcp_write(&tcpbuf, sock, hs_buf, strlen(hs_buf) );
		sprintf( hs_buf, "<div class='hk'><span class='hk-l'>Clients connected</span><span class='hk-v'>%d</span><span class='hk-s'>across all protocols</span></div>", hs_clients);
		tcp_write(&tcpbuf, sock, hs_buf, strlen(hs_buf) );
		sprintf( hs_buf, "<div class='hk'><span class='hk-l'>ECM requests</span><span class='hk-v'>%d</span><span class='hk-s'>since start</span></div>", hs_tot);
		tcp_write(&tcpbuf, sock, hs_buf, strlen(hs_buf) );
		if (hs_okpct>=0) sprintf( hs_buf, "<div class='hk'><span class='hk-l'>ECM answered</span><span class='hk-v'>%d<small>%%</small></span><span class='hk-s %s'>%d of %d</span></div>", hs_okpct, hs_okpct>=80?"ok":"warn", hs_ok, hs_tot);
		else sprintf( hs_buf, "<div class='hk'><span class='hk-l'>ECM answered</span><span class='hk-v'>--</span><span class='hk-s'>no requests yet</span></div>");
		tcp_write(&tcpbuf, sock, hs_buf, strlen(hs_buf) );
		if (hs_ram>=0) sprintf( hs_buf, "<div class='hk'><span class='hk-l'>Memory in use</span><span class='hk-v'>%d<small>%%</small></span><span class='hk-s %s'>%s</span></div>", hs_ram, hs_ram<85?"ok":"warn", hs_ram<85?"healthy":"high");
		else sprintf( hs_buf, "<div class='hk'><span class='hk-l'>Memory in use</span><span class='hk-v'>--</span><span class='hk-s'>not available</span></div>");
		tcp_write(&tcpbuf, sock, hs_buf, strlen(hs_buf) );
		tcp_writestr(&tcpbuf, sock, "</div></div></div>");
	}

	// === stat sections ===
	tcp_writestr(&tcpbuf, sock, "<div style='display:flex;gap:15px;flex-wrap:wrap;margin:10px 0'>");

	// System
	tcp_writestr(&tcpbuf, sock, "<div class=stat-section style='flex:1;min-width:280px;'>");
	tcp_writestr(&tcpbuf, sock, "<h3 class=stitle >System</h3><div class=stat-value>");
	sprintf( http_buf,"<span class=stat-label>Uptime:</span> %02dd %02d:%02d:%02d<br>", d/(3600*24), (d/3600)%24, (d/60)%60, d%60);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	sprintf( http_buf,"<span class=stat-label>CPU Cores:</span> %ld<br>", sysconf(_SC_NPROCESSORS_ONLN));
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	FILE *fp = fopen ("/proc/loadavg", "r");
	if (fp) {
		float avg1,avg2,avg3;
		char procs[20];
		fscanf(fp, "%f %f %f %s", &avg1,&avg2,&avg3,procs);
		fclose(fp);
		sprintf( http_buf,"<span class=stat-label>Load Average:</span> %01.2f : %01.2f : %01.2f<br><span class=stat-label>Processes:</span> %s<br>", avg1,avg2,avg3,procs);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
	int memtotal=0, memfree=0, memavail=0, memcached=0;
	fp = fopen ("/proc/meminfo", "r");
	if (fp) {
		char line[256];
		while (fgets(line,sizeof(line),fp)) {
			if (!strncmp(line,"MemTotal:",9)) memtotal=atoi(line+9);
			else if (!strncmp(line,"MemFree:",8)) memfree=atoi(line+8);
			else if (!strncmp(line,"MemAvailable:",13)) memavail=atoi(line+13);
			else if (!strncmp(line,"Cached:",7)) memcached=atoi(line+7);
		}
		fclose(fp);
	}
	if (memtotal) {
		sprintf( http_buf,"<span class=stat-label>Total RAM:</span> %d MB<br>", memtotal/1024);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
	if (memavail) {
		sprintf( http_buf,"<span class=stat-label>Free RAM:</span> %d MB", memavail/1024);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		if (memcached) {
			sprintf( http_buf," (%d MB cached)", memcached/1024);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		}
		tcp_writestr(&tcpbuf, sock, "<br>");
	} else if (memfree) {
		sprintf( http_buf,"<span class=stat-label>Free RAM:</span> %d MB", memfree/1024);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		if (memcached) {
			sprintf( http_buf," (%d MB cached)", memcached/1024);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		}
		tcp_writestr(&tcpbuf, sock, "<br>");
	}
	// Process CPU (deltas de /proc/self/stat)
	{
		static unsigned long long last_proc_ticks = 0;
		static unsigned long long last_proc_time = 0;
		fp = fopen ("/proc/self/stat","r");
		if (fp) {
			unsigned long long utime, stime;
			if ( fscanf(fp,"%*d %*s %*c %*d %*d %*d %*d %*d %*u %*u %*u %*u %*u %llu %llu",&utime,&stime)==2 ) {
				unsigned long long now = GetTickCount();
				if (last_proc_time && now>last_proc_time) {
					double cpu = (double)(utime+stime-last_proc_ticks)*1000.0/(now-last_proc_time);
					sprintf( http_buf,"<span class=stat-label>Process CPU:</span> %.1f%%<br>", cpu);
					tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				}
				last_proc_ticks = utime+stime;
				last_proc_time = now;
			}
			fclose(fp);
		}
	}
	struct statvfs sv;
	if (statvfs("/",&sv)==0) {
		sprintf( http_buf,"<span class=stat-label>Disk (/):</span> %llu MB free<br>", (unsigned long long)(sv.f_bfree*sv.f_frsize/1024/1024));
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
	fp = fopen ("/proc/self/statm","r");
	if (fp) {
		long size,resident;
		if (fscanf(fp,"%ld %ld",&size,&resident)==2) {
			sprintf( http_buf,"<span class=stat-label>Process Memory:</span> %ld MB<br>", resident*sysconf(_SC_PAGESIZE)/1024/1024);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		}
		fclose(fp);
	}
	tcp_writestr(&tcpbuf, sock, "</div></div>");

	// Traffic panel (v1.70.0: servers + clients + ECM + referee in one box)
	{
		int actv = 0, ttot = 0, tok = 0;
		int activeecm = 0;
		struct server_data *sw = cfg.server;
		struct cardserver_data *cw = cfg.cardserver;
		ECM_DATA *ecmwalk = ecmdata;
		struct server_data *aw = cfg.server;
		while (sw) { if (!IS_DISABLED(sw->flags)) actv++; sw = sw->next; }
		while (ecmwalk) { if (ecmwalk->dcwstatus==STAT_DCW_WAIT) activeecm++; ecmwalk=ecmwalk->next; if (ecmwalk==ecmdata) break; }
		while (cw) { ttot += cw->ecmaccepted + cw->ecmdenied; tok += cw->ecmok; cw = cw->next; }
		while (aw && !aw->arbiter) aw = aw->next;
		tcp_writestr(&tcpbuf, sock, "<div class=stat-section style='flex:1;min-width:280px;'>");
		tcp_writestr(&tcpbuf, sock, "<h3 class=stitle >Traffic</h3><div class=stat-value>");
		sprintf( http_buf, "<span class=stat-label>Servers:</span> %d active of %d<br>", actv, cfg.totalservers );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		sprintf( http_buf, "<span class=stat-label>Clients connected:</span> %d<br>", connected_all_clients() );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		sprintf( http_buf, "<span class=stat-label>ECMs in progress:</span> %d<br>", activeecm );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		sprintf( http_buf, "<span class=stat-label>ECM total:</span> %d &nbsp; <span class=stat-label>OK:</span> <span style='color:var(--pok)'>%d</span> &nbsp; <span class=stat-label>NOK:</span> <span style='color:var(--pbad)'>%d</span><br>", ttot, tok, ttot-tok );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		if (aw) sprintf( http_buf, "<span class=stat-label>Referee:</span> <span style='color:%s'>%s</span> (%u ask, %u match, %u disagree)", (aw->handle>0)?"var(--pok)":"var(--pbad)", (aw->handle>0)?"online":"offline", g_arbiter_asks, g_arbiter_match, g_arbiter_discorda );
		else sprintf( http_buf, "<span class=stat-label>Referee:</span> none configured" );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_writestr(&tcpbuf, sock, "</div></div></div>");
	}

	// Profiles panel (v1.70.0): only the busiest profiles, the rest is one line
	{
		struct cardserver_data *pw;
		struct cardserver_data *chosen[8];
		int nchosen = 0, nprof = 0, nshown, k, j;
		for (pw = cfg.cardserver; pw; pw = pw->next) {
			if (!strcmp(pw->name,"DEFAULT") || !strcmp(pw->name,"BISS Emu")) continue;
			nprof++;
		}
		for (k=0; k<8; k++) {
			struct cardserver_data *best = NULL;
			int bestn = -1;
			for (pw = cfg.cardserver; pw; pw = pw->next) {
				int n, dup = 0;
				if (!strcmp(pw->name,"DEFAULT") || !strcmp(pw->name,"BISS Emu")) continue;
				n = pw->ecmaccepted + pw->ecmdenied;
				if (n==0 && nprof>8) continue;
				for (j=0; j<nchosen; j++) if (chosen[j]==pw) dup = 1;
				if (dup) continue;
				if (n > bestn) { best = pw; bestn = n; }
			}
			if (!best) break;
			chosen[nchosen++] = best;
		}
		tcp_writestr(&tcpbuf, sock, "<div class=stat-section style='margin:10px 0'><h3 class=stitle >Profiles</h3>");
		if (nchosen) {
			tcp_writestr(&tcpbuf, sock, "<table class=maintable><tr><th>Profile</th><th>Answered</th><th>OK / ECM</th></tr>");
			for (k=0; k<nchosen; k++) {
				int pct = chosen[k]->ecmaccepted ? (chosen[k]->ecmok*100)/chosen[k]->ecmaccepted : 0;
				char cls = pct>=90?'g':(pct>=60?'a':'r');
				sprintf( http_buf, "<tr><td><a href='/profile?id=%d'><b>%s</b></a></td><td><span class='bar'><span class='barfill %c' style='width:%d%%'></span></span><span class='pct'>%d%%</span></td><td>%d / %d</td></tr>",
					chosen[k]->id, chosen[k]->name, cls, pct, pct, chosen[k]->ecmok, chosen[k]->ecmaccepted+chosen[k]->ecmdenied);
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
			tcp_writestr(&tcpbuf, sock, "</table>");
		}
		else tcp_writestr(&tcpbuf, sock, "<div class=stat-value><span style='color:var(--pmuted)'>No ECM traffic yet.</span></div>");
		nshown = nchosen;
		sprintf( http_buf, "<div class=stat-value style='margin-top:8px'>%d profiles configured%s. <a href='/profiles'>Open all profiles</a></div></div>",
			nprof, (nprof>nshown)?", the rest have no ECM traffic":"");
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}

	// v1.62: widgets Fair-Share + Protecoes (lado a lado)
	{
		char fairbuf[1024];
		int fairn = arbiter_fairshare_dump(fairbuf, sizeof(fairbuf));
		tcp_writestr(&tcpbuf, sock, "<div class='trow'>");
		if (fairn) {
			sprintf( http_buf, "<div class='stat-section' style='flex:1;min-width:280px;'><h3 class=stitle>Fair share (last minute)</h3><div class=stat-value>%s</div></div>", fairbuf);
		}
		else {
			sprintf( http_buf, "<div class='stat-section' style='flex:1;min-width:280px;'><h3 class=stitle>Fair share (last minute)</h3><div class=stat-value><span style='color:var(--pmuted)'>no validations</span></div></div>");
		}
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		sprintf( http_buf, "<div class='stat-section' style='flex:1;min-width:280px;'><h3 class=stitle>Protections (since boot)</h3><div class=stat-value>"
			"<span class=stat-label>CW Infected:</span> %u<br>"
			"<span class=stat-label>Rejected:</span> %u<br>"
			"<span class=stat-label>Disagree by Referee:</span> %u<br>"
			"<span class=stat-label>Discard by Referee:</span> %u<br>"
			"<span class=stat-label>Verdict OK:</span> <span style='color:var(--pok)'>%u</span> &nbsp; <span class=stat-label>BLACK:</span> <span style='color:var(--pbad)'>%u</span></div></div>",
			g_hrot_rej, g_agree_rej, g_arbiter_discorda, g_arbiter_discard, g_verdict_ok, g_verdict_black);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_writestr(&tcpbuf, sock, "</div>");
	}


	// v1.51: as seccoes de monitorizacao (Current Ecm Request, Cache Stats,
	// Protecoes & Eventos, Debug Log) moveram-se para a pagina CW Monitoring.

	if (get_action==0) tcp_writestr(&tcpbuf, sock, "</body></html>");
	tcp_flush(&tcpbuf, sock);
}


static uint32_t viewdbgflag = 0;

///////////////////////////////////////////////////////////////////////////////
///////////////////////////////////////////////////////////////////////////////
// v1.45: paginas Cs378x/Camd35 (restauradas da v1.30)
///////////////////////////////////////////////////////////////////////////////

#ifdef CS378X_SRV

void http_age_str(uint32_t sec, char *out, int outsz);

// v1.52 FASE 2: core partilhada cs378x/camd35 (as duas eram 94% iguais)
static void camd35cells(struct camd35_client_data *cli, char cell[11][2048], const char *path)
{
	char temp[2048];
	unsigned int ticks = GetTickCount();
	unsigned int d;
	int i;
	for (i=0; i<11; i++) cell[i][0] = 0;
	// [0] CLIENT: name/user + ponto de estado
	{
		const char *dotc = "o";
		if (cli->connection.status>0) {
			int eac = cli->ecmnb-cli->ecmdenied;
			int n = eac ? (cli->ecmok*100)/eac : 0;
			dotc = n>=90 ? "g" : (n>=60 ? "a" : "r");
		}
		else if (cli->flags&FLAG_DISABLE) dotc = "r";
		sprintf( cell[0],"<span class='dot %s'></span><a href='%s?id=%d'>%s</a>",dotc,path,cli->id,cli->realname?cli->realname:cli->user);
	}
	// [1] IP
	if ( cli->ip ) {
		char *p = getcountrycodebyip(cli->ip);
		if (p) sprintf( cell[1],"<img src='/flag_%s.gif' title='%s'> %s", p, getcountryname(p), (char*)ip2string(cli->ip) ); else sprintf( cell[1],"%s",(char*)ip2string(cli->ip) );
	}
	else strcpy( cell[1], " ");
	// [2] CONNECTED / [10] estado
	if (cli->connection.status>0) {
		if (cli->ecm.busy) strcpy( cell[10], "busy"); else strcpy( cell[10], "online");
		d = (ticks-cli->connection.time)/1000;
		http_age_str(d, cell[2], 2048);
	}
	else {
		strcpy( cell[10], "offline");
		if (cli->flags&FLAG_DELETE) sprintf( cell[2],"Removed");
		else if (cli->flags&FLAG_EXPIRED) sprintf( cell[2],"Expired");
		else if (cli->flags&FLAG_DISABLE) sprintf( cell[2],"Disabled");
		else sprintf( cell[2],"offline");
	}
	// [3] ECM TOTAL / [4] ACCEPTED / [5] OK
	sprintf( cell[3], "%d", cli->ecmnb );
	int ecmaccepted = cli->ecmnb-cli->ecmdenied;
	getstatcell( ecmaccepted, cli->ecmnb, cell[4]);
	getstatcell( cli->ecmok, ecmaccepted, cell[5]);
	// [6] ECM TIME
	if (cli->ecmok) sprintf( cell[6],"%d ms",(cli->ecmoktime/cli->ecmok) ); else sprintf( cell[6],"-- ms");
	// [7] LAST CHANNEL / [8] CAID:IDENT:SID
	if ( cli->lastecm.caid ) {
		if (cli->lastecm.status) sprintf( cell[7],"<span class=success>%s</span>", getchname(cli->lastecm.caid, cli->lastecm.prov, cli->lastecm.sid));
		else sprintf( cell[7],"<span class=failed>%s</span>", getchname(cli->lastecm.caid, cli->lastecm.prov, cli->lastecm.sid));
		sprintf( cell[8], "<span class='muted'>%04x:%06x:%04x</span>", cli->lastecm.caid, cli->lastecm.prov, cli->lastecm.sid );
	}
	else { strcpy( cell[7], " "); strcpy( cell[8], " "); }
	// [9] ACTIONS
	strcpy( cell[9], "<span style='display:inline-flex;gap:2px;white-space:nowrap;'>");
	if ( !(cli->flags&(FLAG_DELETE|FLAG_EXPIRED)) ) {
		if (cli->flags&FLAG_DISABLE) {
			sprintf( temp," <span class='icobtn on' title='Enable' onclick=\"imgrequest('%s?id=%d&action=enable',this);setTimeout('updateDiv()',600)\">ON</span>",path,cli->id);
			strcat( cell[9], temp );
		}
		else {
			sprintf( temp," <span class='icobtn off' title='Disable' onclick=\"imgrequest('%s?id=%d&action=disable',this);setTimeout('updateDiv()',600)\">OFF</span>",path,cli->id);
			strcat( cell[9], temp );
		}
	}
	sprintf( temp," <span class='icobtn del' title='Delete this entry from Clients.cfg' onclick=\"if(confirm('Delete user %s from the config file?')) imgrequest('%s?id=%d&action=delete',this);setTimeout('updateDiv()',900)\">DEL</span>",cli->user,path,cli->id);
	strcat( cell[9], temp );
	// fix v1.70.12: o "path" real da pagina de lista e' "/cs378x"/"/camd35" (c35_row_emit),
	// nao "/cs378xclient" (so' usado pelas funcoes getcs378xcells/getcamd35cells, que ja nao
	// sao chamadas de lado nenhum) -- o botao Edit mandava SEMPRE type=camd35c para clientes
	// cs378x vistos na pagina de lista real. O backend (/editline) fazia entao a procura pelo
	// id errado (getcamd35clientbyid em vez de getcs378xclientbyid), dando quase sempre
	// "Client not found" -- uma 2a causa, independente da do reload automatico (ja corrigida
	// em v1.70.10), para o mesmo sintoma em cs378x. Deteta cs378x por substring, cobrindo
	// qualquer "path" (lista ou o antigo /cs378xclient).
	sprintf( temp," <span class='icobtn ed' title='Edit line (popup)' onclick=\"leOpen('%s',%d)\">Edit</span>", strstr(path,"cs378x")?"cs378xc":"camd35c", cli->id);
	strcat( cell[9], temp );
	strcat( cell[9], "</span>");
}

void getcs378xcells(struct camd35_client_data *cli, char cell[11][2048])
{
	camd35cells(cli, cell, "/cs378xclient");
}

void getcamd35cells(struct camd35_client_data *cli, char cell[11][2048])
{
	camd35cells(cli, cell, "/camd35client");
}

// v1.52 FASE 2: core de contagem cs378x/camd35 (diferem so no criterio de "conectado")
static void c35_clients_core( struct camd35_server_data *cs35, int use_status, int *total, int *connected, int *active )
{
	*total = 0;
	*connected = 0;
	*active = 0;
	while (cs35) {
		struct camd35_client_data *cli = cs35->client;
		struct camd35_client_data *cx = cs35->cacheexclient;
		if (!cli && cx) { cli = cx; cx = NULL; }
		while (cli) {
			(*total)++;
			int conn = use_status ? (cli->connection.status>0) : ((GetTickCount()-cli->lastecmtime) < 90000);
			if (conn) {
				(*connected)++;
				if ( (GetTickCount()-cli->lastecmtime) < 20000 ) (*active)++;
			}
			cli=cli->next; if (!cli) { cli = cx; cx = NULL; }
		}
		cs35 = cs35->next;
	}
}

void total_cs378x_clients( int *total, int *connected, int *active )
{
	c35_clients_core( cfg.cs378x.server, 1, total, connected, active );
}

void cs378x_clients( struct camd35_server_data *cs378x, int *total, int *connected, int *active )
{
	c35_clients_core( cs378x, 1, total, connected, active );
}

void total_camd35_clients( int *total, int *connected, int *active )
{
	c35_clients_core( cfg.camd35.server, 0, total, connected, active );
}

void camd35_clients( struct camd35_server_data *camd35, int *total, int *connected, int *active )
{
	c35_clients_core( camd35, 0, total, connected, active );
}

// v1.51: helpers da tabela do servico local (definidos junto do http_send_camd35)
void http_service_open(struct tcp_buffer_data *tcpbuf, int sock, const char *title);
void http_service_row(struct tcp_buffer_data *tcpbuf, int sock, const char *name, const char *version, const char *keyinfo, int port, int disabled, int online, int total);
void http_service_close(struct tcp_buffer_data *tcpbuf, int sock);
void http_key14hex(const uint8_t *key, char *out, int outsz);

// v1.52 FASE 2: emite uma linha de cliente (formato identico nas 2 paginas)
static void c35_row_emit(struct tcp_buffer_data *tcpbuf, int sock, struct camd35_client_data *cli, int alt, const char *path)
{
	char http_buf[4096];
	char cell[11][2048];
	camd35cells(cli, cell, path);
	snprintf( http_buf, sizeof(http_buf),"\n<tr id=\"Row%d\" class=\"alt%d row-%s\" onMouseOver='setupdateRow(%d)' onMouseOut='setupdateRow(0)'> <td>%s</td><td align=center>%s</td><td align=center class=\"%s\">%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td>%s</td></tr>\n",cli->id,alt,cell[10],cli->id,cell[0],cell[1],cell[10],cell[2],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9]);
	tcp_write(tcpbuf, sock, http_buf, strlen(http_buf) );
}

// v1.52 FASE 2: pagina generica cs378x/camd35 (as duas eram 76% iguais)
static void http_send_c35_page(int sock, http_request *req, const char *path, const char *xmlroot,
	const char *label, const char *title, int menu_page, int use_status,
	struct camd35_server_data *srvlist, int totalservers, int local_camd35)
{
	char http_buf[4096];
	struct tcp_buffer_data tcpbuf;
	char cell[11][2048];

	// Get Params
	char *str_action = isset_get( req, "action");
	char *str_list = isset_get( req, "list");
	char *str_id = isset_get( req, "id"); // server ID
	char *str_clid = isset_get( req, "clid"); // Client ID
	// Param 'action'
	int get_action;
	if (str_action) {
		if (!strcmp(str_action,"div")) get_action = ACTION_DIV;
		else if (!strcmp(str_action,"row")) get_action = ACTION_ROW;
#ifndef PUBLIC
		else if (!strcmp(str_action,"xml")) get_action = ACTION_XML; // Get Clients info in xml
#endif
		else if (!strcmp(str_action,"disable")) get_action = ACTION_DISABLE;
		else if (!strcmp(str_action,"enable")) get_action = ACTION_ENABLE;
		else if (!strcmp(str_action,"status")) get_action = ACTION_STATUS;
		else if (!strcmp(str_action,"debug")) get_action = ACTION_DEBUG;
		// fix v1.70.12: faltava reconhecer "delete" -- o botao DEL da pagina de lista real
		// (cs378x/camd35) caia sempre em ACTION_PAGE.
		else if (!strcmp(str_action,"delete")) get_action = ACTION_DELETE;
		else str_action = NULL;
	}
	if (!str_action) { str_action = "page"; get_action = ACTION_PAGE; }
	/////////////////////////////////////////////
	// fix v1.70.12: ESTA e' a pagina realmente usada pelos botoes on/off/delete das linhas
	// de clientes em /cs378x e /camd35 (ver c35_row_emit: imgrequest('<path>?id=<client id>&
	// action=disable/enable/delete')). "disable"/"enable" ja eram reconhecidos no parsing
	// acima, mas nunca havia nenhum "if (get_action==ACTION_DISABLE)" nesta funcao -- o
	// pedido AJAX caia nos blocos de ACTION_ROW/ACTION_PAGE (nenhum dos dois correspondia),
	// atravessava sem fazer nada e so' devolvia HTTP 200 com a pagina/div re-renderizada --
	// dava a impressao de sucesso (o botao esbatia) mas nao alterava nada. "delete" nem
	// chegava a ser reconhecido como accao valida. Note-se que "id" aqui e' o ID do CLIENTE
	// (tal como enviado pelos botoes), nao do servidor -- esse outro uso de "id" mais abaixo
	// so' se aplica ao carregamento normal da pagina/div (ACTION_PAGE/ACTION_DIV).
	if (get_action==ACTION_DISABLE || get_action==ACTION_ENABLE || get_action==ACTION_DELETE) {
		if (str_id) {
			int cid = atoi(str_id);
			struct camd35_server_data *s35 = srvlist;
			struct camd35_client_data *cli = NULL;
			while (s35 && !cli) {
				// fix v1.70.14: tambem percorre ->cacheexclient (clientes com cacheex_mode>0 ficam
				// nessa lista); antes OFF/ON/DEL em clientes CacheEX nao faziam nada.
				struct camd35_client_data *c = s35->client;
				struct camd35_client_data *cxl = s35->cacheexclient;
				if (!c && cxl) { c = cxl; cxl = NULL; }
				while (c) {
					if ( !(c->flags&FLAG_DELETE) && (c->id==cid) ) { cli = c; break; }
					c = c->next;
					if (!c) { c = cxl; cxl = NULL; }
				}
				s35 = s35->next;
			}
			if (cli) {
				char match[192];
				sprintf( match, "%s USER: %s", use_status?"CS378X":"CAMD35", cli->user);
				if (get_action==ACTION_DISABLE) {
					cli->flags |= FLAG_DISABLE;
					if (cli->connection.status>0) { if (use_status) cs378x_disconnect_cli(cli); else camd35_disconnect_cli(cli); }
					config_line_edit("Clients.cfg", match, 0);
				}
				else if (get_action==ACTION_ENABLE) {
					cli->flags &= ~FLAG_DISABLE;
					config_line_edit("Clients.cfg", match, 1);
				}
				else {
					cli->flags |= (FLAG_DELETE|FLAG_DISABLE);
					if (cli->connection.status>0) { if (use_status) cs378x_disconnect_cli(cli); else camd35_disconnect_cli(cli); }
					config_line_edit("Clients.cfg", match, 2);
				}
			}
		}
		http_send_ok(sock);
		return;
	}
	if (get_action==ACTION_ROW) {
		// Check for XML ROW
		if (str_clid) {
			int id = atoi(str_clid);
			struct camd35_server_data *cs35 = srvlist;
			while (cs35) {
				if (!(cs35->flags&FLAG_DELETE)) {
					struct camd35_client_data *cli = cs35->client;
				struct camd35_client_data *cx = cs35->cacheexclient;
				if (!cli && cx) { cli = cx; cx = NULL; }
					while (cli) {
						if ( !(cli->flags&FLAG_DELETE) && (cli->id==id) ) {
							// Send XML CELLS
							camd35cells(cli, cell, path);
							int i; for(i=0; i<11; i++) xmlescape( cell[i] );
							snprintf( http_buf, sizeof(http_buf), "<%s>\n<c0>%s</c0>\n<c1>%s</c1>\n<c2>%s</c2>\n<c3>%s</c3>\n<c4>%s</c4>\n<c5>%s</c5>\n<c6>%s</c6>\n<c7>%s</c7>\n<c8>%s</c8>\n<c9>%s</c9>\n<c10>%s</c10>\n</%s>\n", xmlroot, cell[0],cell[1],cell[2],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10], xmlroot ); // seguranca: alinhado com as outras paginas XML, nunca excede http_buf[4096]
							http_send_xml( sock, req, http_buf, strlen(http_buf));
						}
						cli = cli->next; if (!cli) { cli = cx; cx = NULL; }
					}
				}
				cs35 = cs35->next;
			}
		}
		return;
	}			

	// Param 'list'
	int get_list = LIST_ALL;
	if (str_list) {
		if (!strcmp(str_list,"connected")) get_list = LIST_CONNECTED;
		else if (!strcmp(str_list,"all")) get_list = LIST_ALL;
		else str_list = NULL;
	}
	if (!str_list) str_list = "all";
	// Param 'id'
	int get_id = 0;
	struct camd35_server_data *cs35 = NULL;
	if (str_id)	{
		get_id = atoi(str_id);
		cs35 = srvlist;
		while (cs35) {
			if (cs35->id == get_id) break;
			cs35 = cs35->next;
		}
		if (!cs35) get_id = 0;
	}
	//
	tcp_init(&tcpbuf);
	tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok) ); // header tambem no div (XHR exige status line)
	if (get_action==ACTION_PAGE) {

		tcp_write(&tcpbuf, sock, http_html, strlen(http_html) );
		tcp_write(&tcpbuf, sock, http_head, strlen(http_head) );
		sprintf( http_buf, html_title, cfg.http.title, title); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_write(&tcpbuf, sock, http_link, strlen(http_link) );
		tcp_write(&tcpbuf, sock, http_style, strlen(http_style) );
		// JS
        tcp_write(&tcpbuf, sock, http_javascript, strlen(http_javascript) );
		tcp_writestr(&tcpbuf, sock, "\n<script type='text/javascript'>");
		// ACTIONS REQUEST
		tcp_writestr(&tcpbuf, sock, "\nfunction imgrequest( url, el )\n{\n	var httpRequest;\n	try { httpRequest = new XMLHttpRequest(); }\n	catch (trymicrosoft) { try { httpRequest = new ActiveXObject('Msxml2.XMLHTTP'); } catch (oldermicrosoft) { try { httpRequest = new ActiveXObject('Microsoft.XMLHTTP'); } catch(failed) { httpRequest = false; } } }\n	if (!httpRequest) { alert('Your browser does not support Ajax.'); return false; }\n	if ( typeof(el)!='undefined' ) {\n		el.onclick = null;\n		el.style.opacity = '0.7';\n		httpRequest.onreadystatechange = function()\n		{\n			if (httpRequest.readyState == 4) if (httpRequest.status == 200) el.style.opacity = '0.3';\n		}\n	}\n	httpRequest.open('GET', url, true);\n	httpRequest.send(null);\n}\n");
		// UPD ROW
		tcp_writestr(&tcpbuf, sock, "\nfunction xmlupdateRow( xmlDoc, id ) \n{\n    var row = document.getElementById(id);\n    	row.cells.item(0).innerHTML = xmlDoc.getElementsByTagName('c0')[0].childNodes[0].nodeValue;\n    row.cells.item(1).innerHTML = xmlDoc.getElementsByTagName('c1')[0].childNodes[0].nodeValue;\n    row.cells.item(2).className = xmlDoc.getElementsByTagName('c2_c')[0].childNodes[0].nodeValue;\n    row.cells.item(2).innerHTML = xmlDoc.getElementsByTagName('c2')[0].childNodes[0].nodeValue;\n    row.cells.item(3).innerHTML = xmlDoc.getElementsByTagName('c3')[0].childNodes[0].nodeValue;\n    row.cells.item(4).innerHTML = xmlDoc.getElementsByTagName('c4')[0].childNodes[0].nodeValue;\n    row.cells.item(5).innerHTML = xmlDoc.getElementsByTagName('c5')[0].childNodes[0].nodeValue;\n    row.cells.item(6).innerHTML = xmlDoc.getElementsByTagName('c6')[0].childNodes[0].nodeValue;\n    row.cells.item(7).innerHTML = xmlDoc.getElementsByTagName('c7')[0].childNodes[0].nodeValue;\n}");
		char url[256];
		sprintf( url, "'%s?action=row&clid='+idx", path);
		sprintf( http_buf, HTTP_UPDATE_ROW, url);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		// UPD DIV
		sprintf( url, "%s?action=div&id=%d&list=%s", path, get_id, str_list);
		sprintf( http_buf, HTTP_UPDATE_DIV, cfg.http.autorefresh*1000, url);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		//
		tcp_writestr(&tcpbuf, sock, "\nfunction start()\n{\n	setautorefresh(autorefresh);\n}");
		tcp_writestr(&tcpbuf, sock, "\n</script>\n");
		tcp_write(&tcpbuf, sock, http_head_, strlen(http_head_) );
		tcp_writestr(&tcpbuf, sock, "<body onload=\"start();\">");
		tcp_write_menu(&tcpbuf, sock, menu_page);
		// Info do servico local (v1.51)
		if (local_camd35) {
			http_service_open(&tcpbuf, sock, "Camd35 Server (servico local, UDP)");
			struct camd35_server_data *box = cfg.camd35.server;
			while ( box ) {
				int btotal, bconnected, bactive;
				camd35_clients( box, &btotal, &bconnected, &bactive );
				char name[64];
				sprintf( name, "Camd35 %d", box->id);
				http_service_row(&tcpbuf, sock, name, "MultiCS r1000 v"VERSION_STR, "--", box->port,
					IS_DISABLED(box->flags)?1:0, box->handle>0, btotal);
				box = box->next;
			}
			http_service_close(&tcpbuf, sock);
		}
		else {
			http_service_open(&tcpbuf, sock, "CCcam Server (servico local)");
			struct cccam_server_data *box = cfg.cccam.server;
			while ( box ) {
				int btotal, bconnected, bactive;
				cccam_clients( box, &btotal, &bconnected, &bactive );
				char nodeid[64];
				sprintf( nodeid, "%02x%02x%02x%02x%02x%02x%02x%02x", cfg.nodeid[0], cfg.nodeid[1], cfg.nodeid[2], cfg.nodeid[3], cfg.nodeid[4], cfg.nodeid[5], cfg.nodeid[6], cfg.nodeid[7]);
				char name[64];
				sprintf( name, "CCcam %d", box->id);
				http_service_row(&tcpbuf, sock, name, cfg.cccam.version, nodeid, box->port,
					IS_DISABLED(box->flags)?1:0, box->handle>0, btotal);
				box = box->next;
			}
			http_service_close(&tcpbuf, sock);
		}
		// DIV
		tcp_writestr(&tcpbuf, sock, "<div id='mainDiv'>");
	}

	int total, connected, active;
	sprintf( http_buf, "<select style=\"width:200px;\" onchange=\"parent.location.href='%s?id='+this.value\">", path);
	tcp_writestr(&tcpbuf, sock, http_buf);
	sprintf( http_buf, "<option value=0>ALL (%d)</option>", totalservers);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	struct camd35_server_data *tmp = srvlist;
	while (tmp) {
		if (get_id==tmp->id) sprintf( http_buf, "<option value=%d selected>[%d] %s %d</option>",tmp->id,tmp->port, label, tmp->id );
		else sprintf( http_buf, "<option value=%d>[%d] %s %d</option>",tmp->id,tmp->port, label, tmp->id );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tmp = tmp->next;
	}
	tcp_writestr(&tcpbuf, sock, "</select> ");
	//
	if (cs35) c35_clients_core( cs35, use_status, &total, &connected, &active );
	else c35_clients_core( srvlist, use_status, &total, &connected, &active );
	char *class1 = "button"; char *class2 = "sbutton";
	char *class;
	if (get_list==LIST_ACTIVE) class = class2; else class = class1;
	sprintf( http_buf, "<input type=button class=%s onclick=\"parent.location='%s?id=%d&amp;list=active'\" value='Active Clients (%d)'>", class, path, get_id, active);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	if (get_list==LIST_CONNECTED) class = class2; else class = class1;
	sprintf( http_buf, " <input type=button class=%s onclick=\"parent.location='%s?id=%d&amp;list=connected'\" value='Connected Clients (%d)'>", class, path, get_id, connected);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	if (get_list==LIST_ALL) class = class2; else class = class1;
	sprintf( http_buf, " <input type=button class=%s onclick=\"parent.location='%s?id=%d&amp;list=all'\" value='All Clients (%d)'>", class, path, get_id, total);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	//
	if (cs35) { // One Server Selected
		// Table
		sprintf( http_buf, "\n<table class=maintable width=100%%><tr><th style='text-align:center'>Client</th><th style='text-align:center'>IP</th><th style='text-align:center'>Connected</th><th style='text-align:center'>Ecm Total</th><th style='text-align:center'>Ecm Accepted</th><th style='text-align:center'>Ecm OK</th><th style='text-align:center'>Ecm Time</th><th style='text-align:center'>Last Channel</th><th style='text-align:center'>Caid : Ident : Sid</th><th style='width:110px;min-width:110px;text-align:center'>Actions</th></tr>");
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		struct camd35_client_data *cli = cs35->client;
				struct camd35_client_data *cx = cs35->cacheexclient;
				if (!cli && cx) { cli = cx; cx = NULL; }
		int alt=0;
		if (get_list==LIST_ACTIVE) {
			while (cli) {
				if ( ((!use_status)||(cli->connection.status>0)) && ((GetTickCount()-cli->lastecmtime) < 20000) ) {
					if (alt==1) alt=2; else alt=1;
					c35_row_emit(&tcpbuf, sock, cli, alt, path);
				}
				cli = cli->next; if (!cli) { cli = cx; cx = NULL; }
			}
		}
		else if (get_list==LIST_CONNECTED) {
			while (cli) {
				if ( use_status ? (cli->connection.status>0) : ((GetTickCount()-cli->lastecmtime) < 90000) ) {
					if (alt==1) alt=2; else alt=1;
					c35_row_emit(&tcpbuf, sock, cli, alt, path);
				}
				cli = cli->next; if (!cli) { cli = cx; cx = NULL; }
			}
		}
		else { // ALL
			while (cli) {
				if (alt==1) alt=2; else alt=1;
				c35_row_emit(&tcpbuf, sock, cli, alt, path);
				cli = cli->next; if (!cli) { cli = cx; cx = NULL; }
			}
		}
		sprintf( http_buf, "\n</table>");
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
	else {
		// Table
		tcp_writestr(&tcpbuf,sock, "\n<table class=maintable width=100%>");
		tcp_writestr(&tcpbuf,sock, "\n<tr><th style='text-align:center'>Client</th><th style='text-align:center'>IP</th><th style='text-align:center'>Connected</th><th style='text-align:center'>Ecm Total</th><th style='text-align:center'>Ecm Accepted</th><th style='text-align:center'>Ecm OK</th><th style='text-align:center'>Ecm Time</th><th style='text-align:center'>Last Channel</th><th style='text-align:center'>Caid : Ident : Sid</th><th style='width:110px;min-width:110px;text-align:100px'>Actions</th></tr>");
		int alt=0;
		cs35 = srvlist;
		while (cs35) {
			int total2, connected2, active2;
			c35_clients_core( cs35, use_status, &total2, &connected2, &active2 );
			if ( (get_list==LIST_ACTIVE) && active2 ) {
				snprintf( http_buf, sizeof(http_buf),"\n<tr><td class=alt3 colspan=12> %s %d (%d)</td></tr>", label, cs35->id, active2); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				struct camd35_client_data *cli = cs35->client;
				struct camd35_client_data *cx = cs35->cacheexclient;
				if (!cli && cx) { cli = cx; cx = NULL; }
				while (cli) {
					if ( ((!use_status)||(cli->connection.status>0)) && ((GetTickCount()-cli->lastecmtime) < 20000) ) {
						if (alt==1) alt=2; else alt=1;
						c35_row_emit(&tcpbuf, sock, cli, alt, path);
					}
					cli = cli->next; if (!cli) { cli = cx; cx = NULL; }
				}
			}
			else if ( (get_list==LIST_ALL) && total2 ) {
				snprintf( http_buf, sizeof(http_buf),"\n<tr><td class=alt3 colspan=12> %s %d (%d)</td></tr>", label, cs35->id, total2); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				struct camd35_client_data *cli = cs35->client;
				struct camd35_client_data *cx = cs35->cacheexclient;
				if (!cli && cx) { cli = cx; cx = NULL; }
				while (cli) {
					if (alt==1) alt=2; else alt=1;
					c35_row_emit(&tcpbuf, sock, cli, alt, path);
					cli = cli->next; if (!cli) { cli = cx; cx = NULL; }
				}
			}
			else if ( (get_list==LIST_CONNECTED) && connected2 ) {
				snprintf( http_buf, sizeof(http_buf),"\n<tr><td class=alt3 colspan=12> %s %d (%d)</td></tr>", label, cs35->id, connected2); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				struct camd35_client_data *cli = cs35->client;
				struct camd35_client_data *cx = cs35->cacheexclient;
				if (!cli && cx) { cli = cx; cx = NULL; }
				while (cli) {
					if ( use_status ? (cli->connection.status>0) : ((GetTickCount()-cli->lastecmtime) < 90000) ) {
						if (alt==1) alt=2; else alt=1;
						c35_row_emit(&tcpbuf, sock, cli, alt, path);
					}
					cli = cli->next; if (!cli) { cli = cx; cx = NULL; }
				}
			}
			cs35 = cs35->next;
		}
		sprintf( http_buf, "</table>");
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
	if (get_action==ACTION_PAGE) {
		tcp_writestr(&tcpbuf, sock, "</div>");
		tcp_writestr(&tcpbuf, sock, "</body></html>");
	}

	tcp_flush(&tcpbuf, sock);
}

void http_send_cs378x(int sock, http_request *req)
{
	http_send_c35_page( sock, req, "/cs378x", "cs378x", "cs378x", "Cs378x (TCP)", PAGE_CS378X, 1, cfg.cs378x.server, cfg.cs378x.totalservers, 0 );
}

void http_send_camd35(int sock, http_request *req)
{
	http_send_c35_page( sock, req, "/camd35", "camd35", "camd35", "Camd35 (UDP)", PAGE_CAMD35, 0, cfg.camd35.server, cfg.camd35.totalservers, 1 );
}


///////////////////////////////////////////////////////////////////////////////

void http_send_cs378x_client(int sock, http_request *req)
{
	char http_buf[4*MAX_ECM_SIZE]; // v1.70.26: dump de ECM grande nao cabia em 2048
	struct tcp_buffer_data tcpbuf;

	// Get Params
	char *str_action = isset_get( req, "action");
	char *str_id = isset_get( req, "id"); // Client ID
	char *str_name = isset_get( req, "name"); // Client NAME
	char *str_srvid = isset_get( req, "srvid"); // CCcam Server ID

	// Action
	int get_action = ACTION_PAGE;
	if (str_action) {
		if (!strcmp(str_action,"div")) get_action = ACTION_DIV;
		else if (!strcmp(str_action,"row")) get_action = ACTION_ROW;
		else if (!strcmp(str_action,"disable")) get_action = ACTION_DISABLE;
		else if (!strcmp(str_action,"enable")) get_action = ACTION_ENABLE;
		else if (!strcmp(str_action,"status")) get_action = ACTION_STATUS;
		else if (!strcmp(str_action,"debug")) get_action = ACTION_DEBUG;
		else if (!strcmp(str_action,"dbginfo")) get_action = ACTION_DBGINFO;
		else if (!strcmp(str_action,"update")) get_action = ACTION_UPDATE;
		// fix v1.70.12: faltava reconhecer "delete" (ao contrario de newcamd/cccam/mgcamd,
		// que ja tinham); o botao DEL caia sempre em ACTION_PAGE e nao fazia nada.
		else if (!strcmp(str_action,"delete")) get_action = ACTION_DELETE;
		else str_action = NULL;
	}
	if (!str_action) { str_action = "page"; get_action = ACTION_PAGE; }

	/////////////////////////////////////////////

	// GET CLIENT
	struct camd35_client_data *cli = NULL;
	if (str_id) cli = getcs378xclientbyid( atoi(str_id) );
	// fix v1.70.10: "return" nu, sem resposta HTTP, deixava a ligacao AJAX pendurada -- o
	// browser nunca recebia status 200 (nem nenhum), por isso on/off/delete pareciam "nao
	// fazer nada". Alinhado com o padrao do newcamd/cccam/mgcamd: redireciona para a lista.
	if (!cli) { http_send_redirect(sock, "/cs378x"); return; }
	//
	if (get_action==ACTION_DISABLE) {
		cli->flags |= FLAG_DISABLE;
		if (cli->connection.status>0) cs378x_disconnect_cli(cli);
		// v1.70.9: persistente - comenta a linha no Clients.cfg
		{
			char match[192];
			sprintf( match, "CS378X USER: %s", cli->user); // fix: faltava persistir o disable/enable (so mexia em memoria, revertia no restart)
			config_line_edit("Clients.cfg", match, 0);
		}
		http_send_ok(sock);
		return;
	}
	else if (get_action==ACTION_ENABLE) {
		cli->flags &= ~FLAG_DISABLE;
		// v1.70.9: persistente - descomenta a linha no Clients.cfg
		{
			char match[192];
			sprintf( match, "CS378X USER: %s", cli->user); // fix: faltava persistir o disable/enable (so mexia em memoria, revertia no restart)
			config_line_edit("Clients.cfg", match, 1);
		}
		http_send_ok(sock);
		return;
	}
	else if (get_action==ACTION_DELETE) {
		// fix v1.70.12: DELETE nao estava implementado (so' newcamd/cccam/mgcamd tinham) --
		// remove a linha CS378X USER do Clients.cfg, alinhado com o padrao dos outros protocolos.
		cli->flags |= (FLAG_DELETE|FLAG_DISABLE);
		if (cli->connection.status>0) cs378x_disconnect_cli(cli);
		{
			char match[192];
			sprintf( match, "CS378X USER: %s", cli->user);
			config_line_edit("Clients.cfg", match, 2);
		}
		http_send_ok(sock);
		return;
	}
	else if (get_action==ACTION_STATUS) {
		if (cli->connection.status>0) http_send_text(sock,"connected"); else http_send_text(sock,"disconnected");
		return;
	}
	else if (get_action==ACTION_DEBUG) {
		flagdebug = getdbgflag( DBG_CS378X, 0, cli->id);
		http_send_ok(sock);
		return;
	}
	else if (get_action==ACTION_DBGINFO) {
		char dbg[1024];
		sprintf( dbg, "<div class='dbginfo'><b>%s</b> | IP: %s | Status: %s<br>ECM: %d requests, %d denied, %d OK | Last ECM: %us ago | Last DCW: %us ago</div>",
			cli->user, (char*)ip2string(cli->ip),
			cli->connection.status>0?"CONNECTED":(cli->connection.status<0?"CONNECTING...":"OFFLINE"),
			cli->ecmnb, cli->ecmdenied, cli->ecmok,
			cli->lastecmtime?(GetTickCount()-cli->lastecmtime)/1000:0,
			cli->lastdcwtime?(GetTickCount()-cli->lastdcwtime)/1000:0);
		http_send_text(sock, dbg);
		return;
	}
	else if (get_action==ACTION_UPDATE) {
/*		char *str = isset_get( req, "expire"); // Client ID
		if (str) {
			if ( (str[4]=='-')&&(str[7]=='-') ) strptime(  str, "%Y-%m-%d %H", &cli->enddate);
			else if ( (str[2]=='-')&&(str[5]=='-') ) strptime(  str, "%d-%m-%Y %H", &cli->enddate);
		}
		str = isset_get( req, "active"); // Client ID
		if (str) {
			if (str[0]=='0') {
				cli->flags |= FLAG_DISABLE;
				if (cli->connection.status>0) cs378x_disconnect_cli(cli);
			}
			else cli->flags &= ~FLAG_DISABLE;
		}*/
		http_send_text(sock, "OK");
		return;
	}

	//
	tcp_init(&tcpbuf);
	tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok) ); // header tambem no div (XHR exige status line)
	if (get_action==ACTION_PAGE) {

		tcp_write(&tcpbuf, sock, http_html, strlen(http_html) );
		tcp_write(&tcpbuf, sock, http_head, strlen(http_head) );
		sprintf( http_buf, html_title, cfg.http.title, "Cs378x Client"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_write(&tcpbuf, sock, http_link, strlen(http_link) );
		tcp_write(&tcpbuf, sock, http_style, strlen(http_style) );
		// JS
        tcp_write(&tcpbuf, sock, http_javascript, strlen(http_javascript) );
		tcp_writestr(&tcpbuf, sock, "\n<script type='text/javascript'>");
		// UPD DIV
		char url[256];
		sprintf( url, "/cs378xclient?id=%d&action=div", cli->id);
		sprintf( http_buf, HTTP_UPDATE_DIV, cfg.http.autorefresh*1000, url);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		//
		tcp_writestr(&tcpbuf, sock, "\nfunction start()\n{\n	setautorefresh(autorefresh);\n}");
		tcp_writestr(&tcpbuf, sock, "\n</script>\n");
		tcp_write(&tcpbuf, sock, http_head_, strlen(http_head_) );
		tcp_writestr(&tcpbuf, sock, "<body onload=\"start();\">");
		tcp_write_menu(&tcpbuf, sock,0);
		// DIV
		tcp_writestr(&tcpbuf, sock, "<div id='mainDiv'>");
	}

	tcp_writestr(&tcpbuf, sock, "<table style=\"padding:0px; margin:0px;\" width=\"100%%\"><tbody>\n" );
	tcp_writestr(&tcpbuf, sock, "<tr><td style=\"vertical-align:top; width:400px;\">\n" );

	tcp_writestr(&tcpbuf, sock, "<table class=infotable><tbody>\n<tr><th colspan=2>Client Informations</th></tr>\n" );
	// NAME
	snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>User name</td><td class=right>%s</td></tr>\n",cli->user);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	// Connection Time
	if (cli->connection.status>0) {
		tcp_writestr(&tcpbuf, sock, "<tr><td class=left>Status</td><td class=right>Connected</td></tr>\n");
		uint32_t d = (GetTickCount()-cli->connection.time)/1000;
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Connection time</td><td class=right>%02dd %02d:%02d:%02d</td></tr>\n", d/(3600*24), (d/3600)%24, (d/60)%60, d%60);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		// IP
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>IP Address</td><td class=right>%s</td></tr>\n",(char*)ip2string(cli->ip) );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		/*// Program ID
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Client Program</td><td class=right>%s(%04x)</td></tr>",programid(cli->progid), cli->progid );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );*/
	}
	else {
		tcp_writestr(&tcpbuf, sock, "<tr><td class=left>Status</td><td class=right>Disconnected</td></tr>\n");
		if ( cli->connection.lastseen ) {
			uint32_t d = (GetTickCount()-cli->connection.lastseen)/1000;
			snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Last Seen</td><td class=right>%02dd %02d:%02d:%02d</td></tr>\n", d/(3600*24),(d/3600)%24,(d/60)%60,d%60);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		}
	}
	// UPTIME
	if ( cli->connection.uptime || (cli->connection.status>0) ) {
		uint32_t uptime;
		if (cli->connection.status>0) uptime = (GetTickCount()-cli->connection.time)+cli->connection.uptime; else uptime = cli->connection.uptime;
		uptime /= 1000;
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Uptime</td><td class=right>%02dd %02d:%02d:%02d</td></tr>",uptime/(3600*24),(uptime/3600)%24,(uptime/60)%60,uptime%60);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
#ifdef CHECK_NEXTDCW
	snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>DCW CHECK</td><td class=right>%s</td></tr>", yesno(cli->dcwcheck) );
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
#endif
	tcp_writestr(&tcpbuf, sock, "</tbody></table><br>\n" );


	// INFO
	struct client_info_data *info = cli->info;
	if (info) {
		tcp_writestr(&tcpbuf, sock, "<table class=\"infotable\"><tbody>\n" );
		tcp_writestr(&tcpbuf, sock, "<tr><th colspan=2>Additional Informations</th></tr>\n" );
		while (info) {
			snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>%s</td><td class=right>%s</td></tr>\n",info->name,info->value);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			info = info->next;
		}
		tcp_writestr(&tcpbuf, sock, "</tbody></table><br>\n" );
	}

	// Ecm Stat
	tcp_writestr(&tcpbuf, sock, "<table class=\"infotable\"><tbody>\n" );
	tcp_writestr(&tcpbuf, sock, "<tr><th colspan=2>ECM Statistics</th></tr>\n" );
	int ecmaccepted = cli->ecmnb-cli->ecmdenied;
	sprintf( http_buf, "<tr><td class=left>Total ECM requests</td><td class=right>%d</td></tr>\n", cli->ecmnb);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	sprintf( http_buf, "<tr><td class=left>Accepted ECM requests</td><td class=right>%d</td></tr>\n", ecmaccepted);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	sprintf( http_buf, "<tr><td class=left>Good ECM answer</td><td class=right>%d</td></tr>\n", cli->ecmok);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	//Ecm Time
	if (cli->ecmok) {
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Average Time</td><td class=right>%d ms</td></tr>\n",(cli->ecmoktime/cli->ecmok) );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
//#ifdef SRV_CSCACHE
//	sprintf( http_buf, "<tr><td class=left>Cached CW</td><td class=right>%d</td></tr>\n", cli->cachedcw);
//	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
//#endif
	// Freeze
	snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Total Freeze</td><td class=right>%d</td></tr>\n", cli->freeze);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	tcp_writestr(&tcpbuf, sock, "</tbody></table><br>\n" );


	tcp_writestr(&tcpbuf, sock, "</td><td style=\"vertical-align:top;\">\n" );

	//Last Used Share
	if ( cli->lastecm.caid ) {
		tcp_writestr(&tcpbuf, sock, "<table class=\"infotable\"><tbody>\n" );
		tcp_writestr(&tcpbuf, sock, "<tr><th>Last Used share</th></tr>\n");
		// Decode Status
		if (cli->lastecm.status)
			snprintf( http_buf, sizeof(http_buf),"<tr><td>Decode success</td></tr>\n");
		else
			snprintf( http_buf, sizeof(http_buf),"<tr><td>Decode failed</td></tr>\n");
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		// Channel
		snprintf( http_buf, sizeof(http_buf),"<tr><td>Channel %s (%dms) %s</td></tr>\n", getchname(cli->lastecm.caid, cli->lastecm.prov, cli->lastecm.sid) , cli->lastecm.decodetime, str_laststatus[cli->lastecm.status] );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

		// Server
		if ( (GetTickCount()-cli->ecm.recvtime) < 20000 ) {
			// From ???
			if (cli->lastecm.status) {
				tcp_writestr(&tcpbuf, sock, "<tr><td>From ");
				src2string(cli->lastecm.dcwsrctype, cli->lastecm.dcwsrcid, http_buf );
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				tcp_writestr(&tcpbuf, sock, "</td></tr>");
			}
			// Last ECM
			ECM_DATA *ecm = cli->lastecm.request;
			// ECM
			snprintf( http_buf, sizeof(http_buf),"<tr><td>ECM(%d): ", ecm->ecmlen); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			array2hex( ecm->ecm, http_buf, ecm->ecmlen );	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			sprintf( http_buf,"</td></tr>\n"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			// DCW
			if (cli->lastecm.status) {
				snprintf( http_buf, sizeof(http_buf),"<tr><td>CW: ");	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				array2hex( ecm->cw, http_buf, 16 );	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				sprintf( http_buf,"</td></tr>\n"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
#ifdef CHECK_NEXTDCW
			if ( ecm->lastdecode.ecm && (ecm->lastdecode.counter>0) ) {
				snprintf( http_buf, sizeof(http_buf),"<tr><td>Previous CW: "); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				array2hex( ecm->lastdecode.dcw, http_buf, 16 ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				tcp_writestr(&tcpbuf, sock, "</td></tr>\n");
				if (ecm->lastdecode.error) {
					snprintf( http_buf, sizeof(http_buf),"<tr><td>Errors = %d</td></tr>\n", ecm->lastdecode.error);
					tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				}
				snprintf( http_buf, sizeof(http_buf),"<tr><td>Total Cycles = %d</td></tr>\n<tr><td>ECM Interval = %ds</td></tr>\n", ecm->lastdecode.counter, ecm->lastdecode.dcwchangetime/1000);
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
#endif
			// Last used share (status do ultimo decode)
			if (cli->lastecm.status==1) {
				tcp_writestr(&tcpbuf, sock, "<tr><td class=success>Decode Success</td></tr>");
			}
			else if (cli->lastecm.status==2) {
				snprintf( http_buf, sizeof(http_buf),"<tr><td class=nok-yellow>channel %s (%dms) NOK (BISS EMU)</td></tr>", getchname(cli->lastecm.caid, cli->lastecm.prov, cli->lastecm.sid), cli->lastecm.decodetime);
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
			//
			if (ecm->server[0].srvid) {
				sprintf( http_buf, "<tr><td><table class='infotable'><tbody><tr><th width='30px'>ID</th><th width='250px'>Server</th><th width='50px'>Status</th><th width='70px'>Start time</th><th width='70px'>End time</th><th width='90px'>Elapsed time</th><th>CW</th></tr></tbody>");
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				int i;
				for(i=0; i<20; i++) {
					if (!ecm->server[i].srvid) break;
					char* str_srvstatus[] = { "WAIT", "OK", "NOK", "BUSY" };
					struct server_data *srv = getsrvbyid(ecm->server[i].srvid);
					if (srv) {
						snprintf( http_buf, sizeof(http_buf),"<tr><td>%d</td><td>%s:%d</td><td>%s</td><td>%dms</td>", i+1, srv->host->name, srv->port, str_srvstatus[ecm->server[i].flag], ecm->server[i].sendtime - ecm->recvtime );
						tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
						// Recv Time
						if (ecm->server[i].statustime>ecm->server[i].sendtime)
							sprintf( http_buf,"<td>%dms</td><td>%dms</td>", ecm->server[i].statustime - ecm->recvtime, ecm->server[i].statustime-ecm->server[i].sendtime );
						else
							sprintf( http_buf,"<td>--</td><td>--</td>");
						tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
						// DCW
						if (ecm->server[i].flag==ECM_SRV_REPLY_GOOD) {
							sprintf( http_buf,"<td>"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
							array2hex( ecm->server[i].dcw, http_buf, 16 );	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
							sprintf( http_buf,"</td>"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
						}
						else {
							sprintf( http_buf,"<td>--</td>");
							tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
						}
						sprintf( http_buf,"</tr>");
						tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					}
				}
				tcp_writestr(&tcpbuf, sock, "</tbody></table></td></tr>\n" );
			}
		}
		tcp_writestr(&tcpbuf, sock, "</tbody></table><br>\n" );
	}

	// Current Busy Ecm
	if (cli->ecm.busy) {
		ECM_DATA *ecm = cli->ecm.request;
		if (ecm) http_send_ecmstatus(&tcpbuf, sock, ecm);
	}

	tcp_writestr(&tcpbuf, sock, "</td></tr></tbody></table>" );

	if (get_action==ACTION_PAGE) {
		tcp_writestr(&tcpbuf, sock, "</div>");
		tcp_writestr(&tcpbuf, sock, "</body></html>");
	}
	tcp_flush(&tcpbuf, sock);
}


#endif

















#ifdef CAMD35_SRV

// v1.51: protocolo + software real do cliente (detectado do progid)
static void http_client_proto(struct cs_client_data *cli, char *out, int outsz)
{
	const char *p = programid(cli->progid);
	snprintf(out, outsz, "Newcamd (%s)", p && p[0] ? p : "?");
}

// v1.51: idade compacta (20s | 3m 2s | 4h 23m 20s | 1d 3h 45m 2s)
void http_age_str(uint32_t sec, char *out, int outsz)
{
	if (sec < 60) snprintf(out, outsz, "%us", sec);
	else if (sec < 3600) snprintf(out, outsz, "%um %us", sec/60, sec%60);
	else if (sec < 86400) snprintf(out, outsz, "%uh %um %us", sec/3600, (sec/60)%60, sec%60);
	else snprintf(out, outsz, "%ud %uh %um %us", sec/86400, (sec/3600)%24, (sec/60)%60, sec%60);
}

void http_service_open(struct tcp_buffer_data *tcpbuf, int sock, const char *title)
{
	char http_buf[512];
	tcp_writestr(tcpbuf, sock, "<div style='margin:12px 12px 0 12px'><div class=stat-section style='margin:0'>");
	sprintf( http_buf, "<h3 class=stitle>%s</h3>", title);
	tcp_writestr(tcpbuf, sock, http_buf);
	tcp_writestr(tcpbuf, sock, "<table class=maintable><tr><th>Server Name</th><th>Version</th><th>NodeID / DesKey</th><th>Port</th><th>Status</th><th>Connected</th><th>Total</th></tr>");
}

void http_service_row(struct tcp_buffer_data *tcpbuf, int sock,
	const char *name, const char *version, const char *keyinfo,
	int port, int disabled, int online, int total)
{
	char http_buf[1024];
	const char *st = disabled ? "<span class='icobtn off' style='font-size:11px'>disabled</span>" : "<span class='success'>running</span>";
	const char *conn = online ? "<span class='success'>online</span>" : "<span class='failed'>offline</span>";
	sprintf( http_buf, "<tr><td class=left><b>%s</b></td><td>%s</td><td class='mono' style='font-size:11px'>%s</td><td>%d</td><td>%s</td><td>%s</td><td><b>%d</b></td></tr>",
		name, version, keyinfo, port, st, conn, total);
	tcp_writestr(tcpbuf, sock, http_buf);
}

void http_service_close(struct tcp_buffer_data *tcpbuf, int sock)
{
	tcp_writestr(tcpbuf, sock, "</table></div></div>");
}

void http_key14hex(const uint8_t *key, char *out, int outsz)
{
	int i, p = 0;
	for (i=0; i<14 && p<outsz-4; i++) p += sprintf(out+p, "%02x ", key[i]);
	if (p>0) out[p-1] = 0; else out[0] = 0;
}

#endif


///////////////////////////////////////////////////////////////////////////////

///////////////////////////////////////////////////////////////////////////////

void http_send_camd35_client(int sock, http_request *req)
{
	char http_buf[4*MAX_ECM_SIZE]; // v1.70.26: dump de ECM grande nao cabia em 2048
	struct tcp_buffer_data tcpbuf;

	// Get Params
	char *str_action = isset_get( req, "action");
	char *str_id = isset_get( req, "id"); // Client ID
	char *str_name = isset_get( req, "name"); // Client NAME
	char *str_srvid = isset_get( req, "srvid"); // CCcam Server ID

	// Action
	int get_action = ACTION_PAGE;
	if (str_action) {
		if (!strcmp(str_action,"div")) get_action = ACTION_DIV;
		else if (!strcmp(str_action,"row")) get_action = ACTION_ROW;
		else if (!strcmp(str_action,"disable")) get_action = ACTION_DISABLE;
		else if (!strcmp(str_action,"enable")) get_action = ACTION_ENABLE;
		else if (!strcmp(str_action,"status")) get_action = ACTION_STATUS;
		else if (!strcmp(str_action,"debug")) get_action = ACTION_DEBUG;
		else if (!strcmp(str_action,"dbginfo")) get_action = ACTION_DBGINFO;
		else if (!strcmp(str_action,"update")) get_action = ACTION_UPDATE;
		// fix v1.70.12: faltava reconhecer "delete" (ao contrario de newcamd/cccam/mgcamd,
		// que ja tinham); o botao DEL caia sempre em ACTION_PAGE e nao fazia nada.
		else if (!strcmp(str_action,"delete")) get_action = ACTION_DELETE;
		else str_action = NULL;
	}
	if (!str_action) { str_action = "page"; get_action = ACTION_PAGE; }

	/////////////////////////////////////////////

	// GET CLIENT
	struct camd35_client_data *cli = NULL;
	if (str_id) cli = getcamd35clientbyid( atoi(str_id) );
	// fix v1.70.10: "return" nu, sem resposta HTTP, deixava a ligacao AJAX pendurada -- o
	// browser nunca recebia status 200 (nem nenhum), por isso on/off/delete pareciam "nao
	// fazer nada". Alinhado com o padrao do newcamd/cccam/mgcamd: redireciona para a lista.
	if (!cli) { http_send_redirect(sock, "/camd35"); return; }
	//
	if (get_action==ACTION_DISABLE) {
		cli->flags |= FLAG_DISABLE;
		if (cli->connection.status>0) camd35_disconnect_cli(cli);
		// v1.70.9: persistente - comenta a linha no Clients.cfg
		{
			char match[192];
			sprintf( match, "CAMD35 USER: %s", cli->user); // fix: faltava persistir o disable/enable (so mexia em memoria, revertia no restart)
			config_line_edit("Clients.cfg", match, 0);
		}
		http_send_ok(sock);
		return;
	}
	else if (get_action==ACTION_ENABLE) {
		cli->flags &= ~FLAG_DISABLE;
		// v1.70.9: persistente - descomenta a linha no Clients.cfg
		{
			char match[192];
			sprintf( match, "CAMD35 USER: %s", cli->user); // fix: faltava persistir o disable/enable (so mexia em memoria, revertia no restart)
			config_line_edit("Clients.cfg", match, 1);
		}
		http_send_ok(sock);
		return;
	}
	else if (get_action==ACTION_DELETE) {
		// fix v1.70.12: DELETE nao estava implementado (so' newcamd/cccam/mgcamd tinham) --
		// remove a linha CAMD35 USER do Clients.cfg, alinhado com o padrao dos outros protocolos.
		cli->flags |= (FLAG_DELETE|FLAG_DISABLE);
		if (cli->connection.status>0) camd35_disconnect_cli(cli);
		{
			char match[192];
			sprintf( match, "CAMD35 USER: %s", cli->user);
			config_line_edit("Clients.cfg", match, 2);
		}
		http_send_ok(sock);
		return;
	}
	else if (get_action==ACTION_STATUS) {
		if (cli->connection.status>0) http_send_text(sock,"connected"); else http_send_text(sock,"disconnected");
		return;
	}
	else if (get_action==ACTION_DEBUG) {
		flagdebug = getdbgflag( DBG_CAMD35, 0, cli->id);
		http_send_ok(sock);
		return;
	}
	else if (get_action==ACTION_DBGINFO) {
		char dbg[1024];
		sprintf( dbg, "<div class='dbginfo'><b>%s</b> | IP: %s | Status: %s<br>ECM: %d requests, %d denied, %d OK | Last ECM: %us ago | Last DCW: %us ago</div>",
			cli->user, (char*)ip2string(cli->ip),
			cli->connection.status>0?"CONNECTED":(cli->connection.status<0?"CONNECTING...":"OFFLINE"),
			cli->ecmnb, cli->ecmdenied, cli->ecmok,
			cli->lastecmtime?(GetTickCount()-cli->lastecmtime)/1000:0,
			cli->lastdcwtime?(GetTickCount()-cli->lastdcwtime)/1000:0);
		http_send_text(sock, dbg);
		return;
	}
	else if (get_action==ACTION_UPDATE) {
/*		char *str = isset_get( req, "expire"); // Client ID
		if (str) {
			if ( (str[4]=='-')&&(str[7]=='-') ) strptime(  str, "%Y-%m-%d %H", &cli->enddate);
			else if ( (str[2]=='-')&&(str[5]=='-') ) strptime(  str, "%d-%m-%Y %H", &cli->enddate);
		}
		str = isset_get( req, "active"); // Client ID
		if (str) {
			if (str[0]=='0') {
				cli->flags |= FLAG_DISABLE;
				if (cli->connection.status>0) camd35_disconnect_cli(cli);
			}
			else cli->flags &= ~FLAG_DISABLE;
		}*/
		http_send_text(sock, "OK");
		return;
	}

	//
	tcp_init(&tcpbuf);
	tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok) ); // header tambem no div (XHR exige status line)
	if (get_action==ACTION_PAGE) {

		tcp_write(&tcpbuf, sock, http_html, strlen(http_html) );
		tcp_write(&tcpbuf, sock, http_head, strlen(http_head) );
		sprintf( http_buf, html_title, cfg.http.title, "Cs358x/Camd35 Client"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_write(&tcpbuf, sock, http_link, strlen(http_link) );
		tcp_write(&tcpbuf, sock, http_style, strlen(http_style) );
		// JS
        tcp_write(&tcpbuf, sock, http_javascript, strlen(http_javascript) );
		tcp_writestr(&tcpbuf, sock, "\n<script type='text/javascript'>");
		// UPD DIV
		char url[256];
		sprintf( url, "/camd35client?id=%d&action=div", cli->id);
		sprintf( http_buf, HTTP_UPDATE_DIV, cfg.http.autorefresh*1000, url);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		//
		tcp_writestr(&tcpbuf, sock, "\nfunction start()\n{\n	setautorefresh(autorefresh);\n}");
		tcp_writestr(&tcpbuf, sock, "\n</script>\n");
		tcp_write(&tcpbuf, sock, http_head_, strlen(http_head_) );
		tcp_writestr(&tcpbuf, sock, "<body onload=\"start();\">");
		tcp_write_menu(&tcpbuf, sock,0);
		// DIV
		tcp_writestr(&tcpbuf, sock, "<div id='mainDiv'>");
	}

	tcp_writestr(&tcpbuf, sock, "<table style=\"padding:0px; margin:0px;\" width=\"100%%\"><tbody>\n" );
	tcp_writestr(&tcpbuf, sock, "<tr><td style=\"vertical-align:top; width:400px;\">\n" );

	tcp_writestr(&tcpbuf, sock, "<table class=infotable><tbody>\n<tr><th colspan=2>Client Informations</th></tr>\n" );
	// NAME
	snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>User name</td><td class=right>%s</td></tr>\n",cli->user);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
#ifdef CHECK_NEXTDCW
	snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>DCW CHECK</td><td class=right>%s</td></tr>", yesno(cli->dcwcheck) );
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
#endif
	tcp_writestr(&tcpbuf, sock, "</tbody></table><br>\n" );


	// INFO
	struct client_info_data *info = cli->info;
	if (info) {
		tcp_writestr(&tcpbuf, sock, "<table class=\"infotable\"><tbody>\n" );
		tcp_writestr(&tcpbuf, sock, "<tr><th colspan=2>Additional Informations</th></tr>\n" );
		while (info) {
			snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>%s</td><td class=right>%s</td></tr>\n",info->name,info->value);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			info = info->next;
		}
		tcp_writestr(&tcpbuf, sock, "</tbody></table><br>\n" );
	}

	// Ecm Stat
	tcp_writestr(&tcpbuf, sock, "<table class=\"infotable\"><tbody>\n" );
	tcp_writestr(&tcpbuf, sock, "<tr><th colspan=2>ECM Statistics</th></tr>\n" );
	int ecmaccepted = cli->ecmnb-cli->ecmdenied;
	sprintf( http_buf, "<tr><td class=left>Total ECM requests</td><td class=right>%d</td></tr>\n", cli->ecmnb);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	sprintf( http_buf, "<tr><td class=left>Accepted ECM requests</td><td class=right>%d</td></tr>\n", ecmaccepted);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	sprintf( http_buf, "<tr><td class=left>Good ECM answer</td><td class=right>%d</td></tr>\n", cli->ecmok);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	//Ecm Time
	if (cli->ecmok) {
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Average Time</td><td class=right>%d ms</td></tr>\n",(cli->ecmoktime/cli->ecmok) );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
//#ifdef SRV_CSCACHE
//	sprintf( http_buf, "<tr><td class=left>Cached CW</td><td class=right>%d</td></tr>\n", cli->cachedcw);
//	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
//#endif
	// Freeze
	snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Total Freeze</td><td class=right>%d</td></tr>\n", cli->freeze);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	tcp_writestr(&tcpbuf, sock, "</tbody></table><br>\n" );


	tcp_writestr(&tcpbuf, sock, "</td><td style=\"vertical-align:top;\">\n" );

	//Last Used Share
	if ( cli->lastecm.caid ) {
		tcp_writestr(&tcpbuf, sock, "<table class=\"infotable\"><tbody>\n" );
		tcp_writestr(&tcpbuf, sock, "<tr><th>Last Used share</th></tr>\n");
		// Decode Status
		if (cli->lastecm.status)
			snprintf( http_buf, sizeof(http_buf),"<tr><td>Decode success</td></tr>\n");
		else
			snprintf( http_buf, sizeof(http_buf),"<tr><td>Decode failed</td></tr>\n");
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		// Channel
		snprintf( http_buf, sizeof(http_buf),"<tr><td>Channel %s (%dms) %s</td></tr>\n", getchname(cli->lastecm.caid, cli->lastecm.prov, cli->lastecm.sid) , cli->lastecm.decodetime, str_laststatus[cli->lastecm.status] );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

		// Server
		if ( (GetTickCount()-cli->ecm.recvtime) < 20000 ) {
			// From ???
			if (cli->lastecm.status) {
				tcp_writestr(&tcpbuf, sock, "<tr><td>From ");
				src2string(cli->lastecm.dcwsrctype, cli->lastecm.dcwsrcid, http_buf );
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				tcp_writestr(&tcpbuf, sock, "</td></tr>");
			}
			// Last ECM
			ECM_DATA *ecm = cli->lastecm.request;
			// ECM
			snprintf( http_buf, sizeof(http_buf),"<tr><td>ECM(%d): ", ecm->ecmlen); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			array2hex( ecm->ecm, http_buf, ecm->ecmlen );	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			sprintf( http_buf,"</td></tr>\n"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			// DCW
			if (cli->lastecm.status) {
				snprintf( http_buf, sizeof(http_buf),"<tr><td>CW: ");	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				array2hex( ecm->cw, http_buf, 16 );	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				sprintf( http_buf,"</td></tr>\n"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
#ifdef CHECK_NEXTDCW
			if ( ecm->lastdecode.ecm && (ecm->lastdecode.counter>0) ) {
				snprintf( http_buf, sizeof(http_buf),"<tr><td>Previous CW: "); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				array2hex( ecm->lastdecode.dcw, http_buf, 16 ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				tcp_writestr(&tcpbuf, sock, "</td></tr>\n");
				if (ecm->lastdecode.error) {
					snprintf( http_buf, sizeof(http_buf),"<tr><td>Errors = %d</td></tr>\n", ecm->lastdecode.error);
					tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				}
				snprintf( http_buf, sizeof(http_buf),"<tr><td>Total Cycles = %d</td></tr>\n<tr><td>ECM Interval = %ds</td></tr>\n", ecm->lastdecode.counter, ecm->lastdecode.dcwchangetime/1000);
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
#endif
			// Last used share (status do ultimo decode)
			if (cli->lastecm.status==1) {
				tcp_writestr(&tcpbuf, sock, "<tr><td class=success>Decode Success</td></tr>");
			}
			else if (cli->lastecm.status==2) {
				snprintf( http_buf, sizeof(http_buf),"<tr><td class=nok-yellow>channel %s (%dms) NOK (BISS EMU)</td></tr>", getchname(cli->lastecm.caid, cli->lastecm.prov, cli->lastecm.sid), cli->lastecm.decodetime);
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
			//
			if (ecm->server[0].srvid) {
				sprintf( http_buf, "<tr><td><table class='infotable'><tbody><tr><th width='30px'>ID</th><th width='250px'>Server</th><th width='50px'>Status</th><th width='70px'>Start time</th><th width='70px'>End time</th><th width='90px'>Elapsed time</th><th>CW</th></tr></tbody>");
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				int i;
				for(i=0; i<20; i++) {
					if (!ecm->server[i].srvid) break;
					char* str_srvstatus[] = { "WAIT", "OK", "NOK", "BUSY" };
					struct server_data *srv = getsrvbyid(ecm->server[i].srvid);
					if (srv) {
						snprintf( http_buf, sizeof(http_buf),"<tr><td>%d</td><td>%s:%d</td><td>%s</td><td>%dms</td>", i+1, srv->host->name, srv->port, str_srvstatus[ecm->server[i].flag], ecm->server[i].sendtime - ecm->recvtime );
						tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
						// Recv Time
						if (ecm->server[i].statustime>ecm->server[i].sendtime)
							sprintf( http_buf,"<td>%dms</td><td>%dms</td>", ecm->server[i].statustime - ecm->recvtime, ecm->server[i].statustime-ecm->server[i].sendtime );
						else
							sprintf( http_buf,"<td>--</td><td>--</td>");
						tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
						// DCW
						if (ecm->server[i].flag==ECM_SRV_REPLY_GOOD) {
							sprintf( http_buf,"<td>"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
							array2hex( ecm->server[i].dcw, http_buf, 16 );	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
							sprintf( http_buf,"</td>"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
						}
						else {
							sprintf( http_buf,"<td>--</td>");
							tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
						}
						sprintf( http_buf,"</tr>");
						tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					}
				}
				tcp_writestr(&tcpbuf, sock, "</tbody></table></td></tr>\n" );
			}
		}
		tcp_writestr(&tcpbuf, sock, "</tbody></table><br>\n" );
	}

	// Current Busy Ecm
	if (cli->ecm.busy) {
		ECM_DATA *ecm = cli->ecm.request;
		if (ecm) http_send_ecmstatus(&tcpbuf, sock, ecm);
	}

	tcp_writestr(&tcpbuf, sock, "</td></tr></tbody></table>" );

	if (get_action==ACTION_PAGE) {
		tcp_writestr(&tcpbuf, sock, "</div>");
		tcp_writestr(&tcpbuf, sock, "</body></html>");
	}
	tcp_flush(&tcpbuf, sock);
}



















// v1.48 VERDICT: endpoint de feedback da box (abriu/nao abriu)
// GET /verdict?caid=1814&prov=5211&sid=9d3&cw=32HEX&ok=1
void http_send_verdict(int sock, http_request *req)
{
	char http_buf[256];
	struct tcp_buffer_data tcpbuf;
	char *s_caid = isset_get( req, "caid");
	char *s_prov = isset_get( req, "prov");
	char *s_sid = isset_get( req, "sid");
	char *s_cw = isset_get( req, "cw");
	char *s_ok = isset_get( req, "ok");
	uint16_t caid = s_caid ? (uint16_t)strtoul(s_caid, NULL, 16) : 0;
	uint32_t provid = s_prov ? (uint32_t)strtoul(s_prov, NULL, 16) : 0;
	uint16_t sid = s_sid ? (uint16_t)strtoul(s_sid, NULL, 16) : 0;
	uint8_t cw[16];
	memset(cw, 0, 16);
	if (s_cw) {
		int i;
		for (i=0; (i<16) && s_cw[i*2] && s_cw[i*2+1]; i++) {
			char b[3] = { s_cw[i*2], s_cw[i*2+1], 0 };
			cw[i] = (uint8_t)strtoul(b, NULL, 16);
		}
	}
	int ok = s_ok ? atoi(s_ok) : 0;
	int r = verdict_report( caid, provid, sid, cw, ok );

	tcp_init(&tcpbuf);
	tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok) );
	sprintf( http_buf, "OK:%d\r\n", r );
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	tcp_flush(&tcpbuf, sock);
}

// v1.70.17: rotulo do reader no Monitoring = name se configurado, senao so o host (sem "-" nem "(host:porta)")
static const char *mon_srvlabel(struct server_data *s)
{
	if (s->name[0]) return s->name;
	if (s->host && s->host->name[0]) return (const char*)s->host->name;
	return "-";
}

// v1.70.21 DCW PROBE: estado das sondas de integridade de um reader (coluna "Probe" do Monitoring)
static void mon_probecell( struct server_data *s, char *out, int sz )
{
	int mode = 0;
	struct cardserver_data *c = cfg.cardserver;
	while (c) { if (c->option.dcw.probe>mode) mode = c->option.dcw.probe; c = c->next; }
	uint32_t total = s->probe_garb_ans + s->probe_garb_nok + s->probe_rep_same + s->probe_rep_diff + s->probe_rep_nok;
	if ( (s->type!=TYPE_NEWCAMD) && (s->type!=TYPE_CCCAM) ) {
		snprintf( out, sz, "<td><span class='muted' title='Probes only run on Newcamd and CCcam readers (the protocols that decode ECMs)'>n/a</span></td>" );
	}
	else if ( !mode && !total ) {
		snprintf( out, sz, "<td><span class='muted' title='DCW PROBE is NO in every profile'>off</span></td>" );
	}
	else if (s->probe_fake) {
		snprintf( out, sz, "<td><span style='color:var(--pbad);font-weight:600' title='This reader answered a garbage ECM with a CW on caid %04X (%u time(s)), so it does not decode: it is an emulator or generator. %s Group %u: readers that returned the same CW belong to the same backend. Replay: %u same / %u different CW.'>FAKE%s</span></td>",
			(unsigned)s->probe_fake_caid, (unsigned)s->probe_garb_ans,
			(mode==2) ? "Excluded on this caid (DCW PROBE: YES)." : "Log-only mode (DCW PROBE: LOG): still being used.",
			(unsigned)s->probe_group, (unsigned)s->probe_rep_same, (unsigned)s->probe_rep_diff,
			(mode==2) ? " (excluded)" : " (log only)" );
	}
	else if (s->probe_garb_nok) {
		snprintf( out, sz, "<td><span style='color:var(--pok);font-weight:600' title='Refused or ignored a garbage ECM %u time(s): behaves like a real card. Replay: %u same / %u different CW.'>OK%s</span></td>",
			(unsigned)s->probe_garb_nok, (unsigned)s->probe_rep_same, (unsigned)s->probe_rep_diff,
			s->probe_rep_diff ? " (CW changes over time)" : "" );
	}
	else {
		snprintf( out, sz, "<td><span class='muted' title='No probe has completed on this reader yet (first one runs about 1 minute after its first good CW, then every DCW PROBE INTERVAL seconds)'>waiting</span></td>" );
	}
}

void http_send_watchdog(int sock, http_request *req)
{
	char http_buf[4096];
	struct tcp_buffer_data tcpbuf;

	// Action (v1.51: autorefresh da pagina de monitorizacao total)
	char *str_action = isset_get( req, "action");
	int get_action = 0;
	if (str_action) {
		if (!strcmp(str_action,"div")) get_action = 1;
		else str_action = NULL;
	}
	if (!str_action) str_action = "page";

	tcp_init(&tcpbuf);
	tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok) );
	if (get_action==0) {
		tcp_write(&tcpbuf, sock, http_html, strlen(http_html) );
		tcp_write(&tcpbuf, sock, http_head, strlen(http_head) );
		 sprintf( http_buf, html_title, cfg.http.title, "Monitoring"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_write(&tcpbuf, sock, http_link, strlen(http_link) );
		tcp_write(&tcpbuf, sock, http_style, strlen(http_style) );
		tcp_write(&tcpbuf, sock, http_javascript, strlen(http_javascript) );
		tcp_writestr(&tcpbuf, sock, "\n<script type='text/javascript'>\nfunction start() { }\n");
		char url[256];
		sprintf( url, "/watchdog?action=div");
		sprintf( http_buf, HTTP_UPDATE_DIV, cfg.http.autorefresh*1000, url);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_writestr(&tcpbuf, sock, "</script>\n");
		tcp_write(&tcpbuf, sock, http_head_, strlen(http_head_) );
		tcp_writestr(&tcpbuf, sock, "<body onload=\"start();\">");
		tcp_write_menu(&tcpbuf, sock, PAGE_WATCHDOG);
		tcp_writestr(&tcpbuf, sock, "<div id='mainDiv'>");
	}

	// === 1. Readers: reputacao + bad-cw cache activo ===
	tcp_writestr(&tcpbuf, sock, "<div class='stat-section' style='margin:10px 0'><h3 class='stitle'>Readers (reputation)</h3>"
		"<table class='maintable'><tr><th>Reader</th><th>Hop</th><th>Health</th><th>cwbad</th><th>Div</th><th>Probe</th><th>Flagged channels</th><th>OK/total</th><th>Last 24 h (15 min per bar, newest on the right)</th></tr>");
	struct server_data *srv = cfg.server;
	while (srv) {
		if (srv->flags&(FLAG_DELETE|FLAG_DISABLE)) { srv = srv->next; continue; } // v1.70.17: servers removidos ou desativados (linha comentada) nao aparecem no Monitoring
		int h = 0, hen = 0;
		h = srv_healthscore_gui(srv, &hen);
		// canais marcados ACTIVOS (entradas nao expiradas)
		int nactive = 0;
		{
			uint32_t ticks = GetTickCount();
			int i;
			for (i=0; i<BADCW_CACHE_MAX; i++) {
				if (!srv->bad_time[i]) continue;
				if ( (uint32_t)(ticks - srv->bad_time[i]) > 3600000 ) continue;
				nactive++;
			}
		}
		// cwbad efectivo (decai como no health: >1800s->0, >600s->metade)
		int cwbad_eff = (int)srv->cwbad;
		if (srv->cwbad_time) {
			uint32_t el = (GetTickCount() - srv->cwbad_time) / 1000;
			if (el > 1800) cwbad_eff = 0;
			else if (el > 600) cwbad_eff = cwbad_eff / 2;
		}
		// fix v1.70.10: mostrava sempre "- (host:port)" quando o servidor nao tinha "name"
		// configurado (o "-" e os parenteses ficavam sempre, mesmo sem nome). Agora mostra o
		// name se configurado, senao o host (sem o "-" nem os parenteses), alinhado com a
		// coluna "readers" da pagina Servers.
		char hopbuf[200];
		if (srv->hop==1) strcpy( hopbuf, "<span class='badge-green' title='hop=1: the cards of this reader are local to it (direct source, preferred by the load balancer)'>direct</span>");
		else if (srv->hop>1) sprintf( hopbuf, "<span title='hop=%d: cards reached through this reader's own chain (circuit)'>circuit (%d)</span>", srv->hop, srv->hop );
		else strcpy( hopbuf, "<span class='muted' title='No hop=N option on this server line. Optional: hop=1 marks a direct source, hop=2+ a circuit.'>not set</span>");
		char probebuf[1024];
		mon_probecell( srv, probebuf, sizeof(probebuf) );
		sprintf( http_buf, "<tr><td>%s</td><td>%s</td><td>%d%s</td><td>%d</td><td>%d</td>",
			mon_srvlabel(srv),
			hopbuf,
			h, hen?"":" (off)", cwbad_eff, srv->divcount );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_write(&tcpbuf, sock, probebuf, strlen(probebuf) );
		sprintf( http_buf, "<td>%d</td><td>%d/%d</td>", nactive, srv->ecmok, srv->ecmnb );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		// v1.70.17: Last 24h = percentagem + tira de 96 celulas (15 min cada, mais recente a direita),
		// cor por % de ECMs OK (verde/amarelo/vermelho), vazio = sem pedidos; marca vermelha no topo = cwbad
		{
			int i, pos = srv->hist_idx;
			uint32_t tnb = 0, tok = 0;
			for (i=0; i<HIST_MAX; i++) { tnb += srv->hist_nb[i]; tok += srv->hist_ok[i]; }
			if (tnb) {
				int tp = (int)((tok*100ULL)/tnb);
				sprintf( http_buf, "<td><div class='h24'><span class='h24pct' style='color:%s' title='%u/%u ECMs OK in the last 24 h'>%d%%</span><span class='h24bar'>",
					tp>=90 ? "var(--pok)" : (tp>=60 ? "var(--pwarn)" : "var(--pbad)"), tok, tnb, tp );
			}
			else strcpy( http_buf, "<td><div class='h24'><span class='h24pct muted'>--</span><span class='h24bar'>");
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			for (i=0; i<HIST_MAX; i++) {
				int sl = (pos + i) % HIST_MAX;
				int nb = srv->hist_nb[sl];
				if (!nb) { tcp_writestr(&tcpbuf, sock, "<i></i>"); continue; }
				int pc2 = (srv->hist_ok[sl]*100)/nb;
				sprintf( http_buf, "<i class='%s%s' title='%d/%d OK (%d%%)%s'></i>",
					pc2>=90 ? "g" : (pc2>=60 ? "y" : "r"), srv->hist_cwbad[sl] ? " cb" : "",
					srv->hist_ok[sl], nb, pc2, srv->hist_cwbad[sl] ? ", cwbad" : "" );
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
			tcp_writestr(&tcpbuf, sock, "</span></div></td></tr>");
		}
		srv = srv->next;
	}
	tcp_writestr(&tcpbuf, sock, "</table></div>");

	// === 2. Bad-cw cache activo (por reader) ===
	tcp_writestr(&tcpbuf, sock, "<div class='stat-section' style='margin:10px 0'><h3 class='stitle'>Active bad-CW cache (channels skipped per reader)</h3>"
		"<table class='maintable'><tr><th>Reader</th><th>Channel</th><th>Flagged for</th></tr>");
	int anybad = 0;
	srv = cfg.server;
	while (srv) {
		if (srv->flags&(FLAG_DELETE|FLAG_DISABLE)) { srv = srv->next; continue; }
		uint32_t ticks = GetTickCount();
		int i;
		for (i=0; i<BADCW_CACHE_MAX; i++) {
			if (!srv->bad_time[i]) continue;
			if ( (uint32_t)(ticks - srv->bad_time[i]) > 3600000 ) { srv->bad_time[i] = 0; continue; }
			sprintf( http_buf, "<tr><td>%s</td><td>%s <span class='muted'>%04x:%04x</span></td><td>%us</td></tr>",
				mon_srvlabel(srv),
				getchname(srv->bad_caid[i], 0, srv->bad_sid[i]), srv->bad_caid[i], srv->bad_sid[i], (ticks - srv->bad_time[i])/1000 );
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			anybad = 1;
		}
		srv = srv->next;
	}
	if (!anybad) tcp_writestr(&tcpbuf, sock, "<tr><td colspan='3'>No active entries - no source is flagged.</td></tr>");
	tcp_writestr(&tcpbuf, sock, "</table></div>");

	// === 2.5 Canais Sem Resposta (deadchan - storm suprimido) ===
	{
		uint16_t dca[20]; uint32_t dcp[20]; uint16_t dcs[20]; uint32_t dag[20];
		int dn = deadchan_top(20, dca, dcp, dcs, dag);
		tcp_writestr(&tcpbuf, sock, "<div class='stat-section' style='margin:10px 0'><h3 class='stitle'>Channels without an answer</h3>"
			"<table class='maintable'><tr><th style='text-align:center'>Channel Name</th><th style='text-align:center'>Caid Ident Sid</th><th style='text-align:center'>ECM Request</th><th style='text-align:center'>Bad ECM/CW</th><th style='text-align:center'>ECM Time</th><th style='text-align:center'>Last CW Get</th></tr>");
		int k;
		for (k=0; k<dn; k++) {
			char agebuf[48];
			if (dag[k]==0xFFFFFFFF) strcpy(agebuf, "never answered");
			else http_age_str(dag[k], agebuf, sizeof(agebuf));
			sprintf( http_buf, "<tr><td>%s</td><td align=center><span class='muted'>%04x:%06x:%04x</span></td><td align=center class='muted'>--</td><td align=center class='muted'>--</td><td align=center class='muted'>--</td><td align=center>%s</td></tr>",
				getchname(dca[k], dcp[k], dcs[k]), dca[k], dcp[k], dcs[k], agebuf );
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		}
		if (!dn) tcp_writestr(&tcpbuf, sock, "<tr><td colspan='6'>No unanswered channels - every request is being answered.</td></tr>");
		tcp_writestr(&tcpbuf, sock, "</table></div>");
	}

	// === 2.6 Budget Engine - Anti-Share Protection ===
	{
		tcp_writestr(&tcpbuf, sock, "<div class='stat-section' style='margin:10px 0'><h3 class='stitle'>Budget Engine - Anti-Share Protection</h3>"
			"<table class='maintable'><tr><th style='text-align:center'>Reader</th><th style='text-align:center'>IP</th><th style='text-align:center'>Port</th><th style='text-align:center'>Usage per minute</th><th style='text-align:center'>Usage limit</th><th style='text-align:center'>Usage percentage</th></tr>");
		srv = cfg.server;
		while (srv) {
			if (srv->flags&(FLAG_DELETE|FLAG_DISABLE)) { srv = srv->next; continue; }
			uint32_t cons = 0, ceiling = 0;
			int pct = 0;
			srv_budget_values(srv, &cons, &ceiling, &pct);
			const char *pc = pct>=90 ? "var(--pbad)" : (pct>=60 ? "var(--pwarn)" : "var(--pok)");
			char consbuf[64];
			if (srv->budget_on) sprintf( consbuf, "%u/min", cons );
			else strcpy( consbuf, "off");
			char limbuf[64];
			if (srv->budget_on) sprintf( limbuf, "%u/min", ceiling );
			else strcpy( limbuf, "--");
			sprintf( http_buf, "<tr><td><b>%s</b></td><td align=center><span class='muted'>%s</span></td><td align=center>%d</td><td align=center>%s</td><td align=center>%s</td><td align=center><span style='color:%s;font-weight:700'>%d%%</span></td></tr>",
				mon_srvlabel(srv), srv->host? (char*)srv->host->name : "-", srv->port, consbuf, limbuf, pc, pct );
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			srv = srv->next;
		}
		tcp_writestr(&tcpbuf, sock, "</table></div>");
	}

	// === 3. Cycle Engine - Canais com Lixo ===
	tcp_writestr(&tcpbuf, sock, "<div class='stat-section' style='margin:10px 0'><h3 class='stitle'>Cycle Engine - junk channels</h3>"
		"<table class='maintable'><tr><th style='text-align:center'>Channel Name</th><th style='text-align:center'>Caid</th><th style='text-align:center'>Ident</th><th style='text-align:center'>SID</th><th style='text-align:center'>Analysed Time (s)</th><th style='text-align:center'>CW/ECM Requests</th><th style='text-align:center'>Bad CW/ECM</th></tr>");
	{
		struct dcwchan_info info[128];
		int n = dcwchan_stats(info, 128);
		int k;
		for (k=0; k<n; k++) {
			char secbuf[32];
			if (info[k].cadence) snprintf(secbuf, sizeof(secbuf), "%d", info[k].cadence/1000);
			else strcpy(secbuf, "-");
			sprintf( http_buf, "<tr><td>%s</td><td align=center>%04x</td><td align=center>%06x</td><td align=center>%04x</td><td align=center>%s</td><td align=center>%d</td><td align=center>%u</td></tr>",
				getchname(info[k].caid, info[k].provid, info[k].sid), info[k].caid, info[k].provid, info[k].sid, secbuf, info[k].samples, info[k].anomalies );
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		}
		if (!n) tcp_writestr(&tcpbuf, sock, "<tr><td colspan='7'>The engine has not learned any channels yet (DCW CYCLE ENGINE learns from traffic).</td></tr>");
	}
	tcp_writestr(&tcpbuf, sock, "</table></div>");

	// === 3.5 NANOS por canal: streams especiais (ex. sport com nano diferente) ===
	{
		uint16_t nca[20]; uint32_t ncp[20]; uint16_t ncs[20]; uint8_t nnn[20], nn1[20], nn2[20];
		int nn = nanoch_top(20, nca, ncp, ncs, nnn, nn1, nn2);
		tcp_writestr(&tcpbuf, sock, "<div class='stat-section' style='margin:10px 0'><h3 class='stitle'>Nanos per channel (streams with more than 1 nano)</h3>"
			"<table class='maintable'><tr><th>Channel</th><th>Nanos seen</th></tr>");
		int k;
		for (k=0; k<nn; k++) {
			char nanosbuf[64];
			if (nnn[k]>=2)
				snprintf(nanosbuf, sizeof(nanosbuf), "%02x / %02x", nn1[k], nn2[k]);
			else
				snprintf(nanosbuf, sizeof(nanosbuf), "%02x", nn1[k]);
			sprintf( http_buf, "<tr><td>%s <span class='muted'>%04x:%06x:%04x</span></td><td>%s</td></tr>",
				getchname(nca[k], ncp[k], ncs[k]), nca[k], ncp[k], ncs[k], nanosbuf );
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		}
		if (!nn) tcp_writestr(&tcpbuf, sock, "<tr><td colspan='2'>No channel has more than 1 nano (all streams are uniform).</td></tr>");
		tcp_writestr(&tcpbuf, sock, "</table></div>");
	}

	// === 6. Current Ecm Request (v1.51: movido do dashboard) ===
	{
		ECM_DATA *ecmreq = NULL;
		ECM_DATA *ecmwalk = ecmdata;
		while (ecmwalk) {
			if (ecmwalk->recvtime) { ecmreq = ecmwalk; break; }
			ecmwalk = ecmwalk->next;
			if (ecmwalk==ecmdata) break;
		}
		tcp_writestr(&tcpbuf, sock, "<div class=stat-section style='margin:10px 0'>");
		tcp_writestr(&tcpbuf, sock, "<h3 class=stitle >Current Ecm Request</h3>");
		if (ecmreq) {
			tcp_writestr(&tcpbuf, sock, "<table class='infotable'><tbody>");
			sprintf( http_buf, "<tr><td>Channel  %04X:%06X:%04X</td></tr>", ecmreq->caid, ecmreq->provid, ecmreq->sid);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			sprintf( http_buf, "<tr><td>Next Cycle = CW%d</td></tr>", ecmreq->cw1cycle==0x80?0:1);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			sprintf( http_buf, "<tr><td>Total Cycles = %d</td></tr>", totalecm);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			sprintf( http_buf, "<tr><td>ECM Interval = %ds</td></tr>", TIME_ECMALIVE/1000);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			tcp_writestr(&tcpbuf, sock, "<tr><td><table class='infotable cwtable'><tbody><tr><th width='30px'>ID</th><th width='250px'>Server</th><th width='50px'>Status</th><th width='70px'>Start time</th><th width='70px'>End time</th><th width='90px'>Elapsed time</th><th class='cwcol'>CW</th></tr>");
			int si;
			for (si=0; si<ecmreq->server_totalsent; si++) {
				struct server_data *esrv = getserverbyid(ecmreq->server[si].srvid);
				if (!esrv) continue;
				char *st = ecmreq->server[si].flag==1 ? "ok" : (ecmreq->server[si].flag==2 ? "fail" : "wait");
				char cwhex[64] = "-";
				if (ecmreq->server[si].flag==1) {
					int ci; char *p=cwhex;
					for (ci=0; ci<16; ci++) { sprintf(p,"%02X ", ecmreq->server[si].dcw[ci]); p+=3; }
				}
				sprintf( http_buf, "<tr><td>%u</td><td>%s:%d</td><td>%s</td><td>%dms</td><td>%dms</td><td>%dms</td><td class='cwcol'>%s</td></tr>",
					ecmreq->server[si].srvid, esrv->host->name, esrv->port, st,
					ecmreq->server[si].sendtime, ecmreq->server[si].statustime,
					ecmreq->server[si].statustime-ecmreq->server[si].sendtime, cwhex);
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
			tcp_writestr(&tcpbuf, sock, "</tbody></table></td></tr></tbody></table>");
		} else {
			tcp_writestr(&tcpbuf, sock, "<p>No ecm request yet.</p>");
		}
		tcp_writestr(&tcpbuf, sock, "</div>");
	}

	// === 7. Cache Stats (v1.51: movido do dashboard) ===
	{
		int cache_total=0, cache_active=0;
		cache_peers( cfg.cache.server, &cache_total, &cache_active );
		sprintf( http_buf, "<div class=stat-section style='margin:10px 0'><h3 class=stitle >Cache Stats</h3><table class=maintable><tr><th>Metric</th><th>Value</th></tr><tr><td>Cache Servers</td><td>%d</td></tr><tr><td>Active Peers</td><td>%d</td></tr><tr><td>Unread SMS</td><td>%d</td></tr></table></div>", cfg.cache.totalservers, cache_active, unreadsms());
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}

	// === 8. Protection Statistics ===
	{
		uint32_t up = prot_uptime_ticks()/1000;
		int gecm=0, gok=0, gnok=0;
		struct cardserver_data *pcs = cfg.cardserver;
		while (pcs) {
			gecm += pcs->ecmaccepted + pcs->ecmdenied;
			gok += pcs->ecmok;
			gnok += pcs->ecmdenied;
			pcs = pcs->next;
		}
		char upbuf[64];
		http_age_str(up, upbuf, sizeof(upbuf));
		tcp_writestr(&tcpbuf, sock, "<div class=stat-section style='margin:10px 0'><h3 class=stitle >Protection Statistics</h3>"
			"<table class=maintable><tr><th style='text-align:center'>Description</th><th style='text-align:center'>Value</th><th style='text-align:center'>Total ECM's</th><th style='text-align:center'>ECM OK</th><th style='text-align:center'>ECM NOK</th><th style='text-align:center'>Channel Name</th><th style='text-align:center'>Caid Ident Sid</th><th style='text-align:center'>Request info</th><th style='text-align:center'>Time</th></tr>");
		sprintf( http_buf, "<tr><td><b>Process uptime</b></td><td align=center>%s</td><td align=center>%d</td><td align=center>%d</td><td align=center>%d</td><td align=center class='muted'>--</td><td align=center class='muted'>--</td><td align=center class='muted'>--</td><td align=center class='muted'>--</td></tr>",
			upbuf, gecm, gok, gnok );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		int evn = 0;
		uint32_t age = 0;
		char *ev = prot_event_get(0, &age);
		while (ev && evn<8) {
			char agebuf[48];
			http_age_str(age/1000, agebuf, sizeof(agebuf));
			char evcopy[200];
			snprintf(evcopy, sizeof(evcopy), "%s", ev);
			// separar o canal se existir no texto (ch xxxx:xxxxxx:xxxx)
			char chname[64] = "--";
			char chsid[64] = "--";
			char *p = strstr(evcopy, "ch ");
			if (p) {
				unsigned int c, pr, s;
				if (sscanf(p, "ch %04x:%06x:%04x", &c, &pr, &s) == 3) {
					snprintf(chsid, sizeof(chsid), "%04x:%06x:%04x", c, pr, s);
					char *cn = getchname((uint16_t)c, pr, (uint16_t)s);
					if (cn) snprintf(chname, sizeof(chname), "%s", cn);
				}
				*p = 0; // o description fica so ate "ch "
			}
			sprintf( http_buf, "<tr><td>%s</td><td align=center class='muted'>--</td><td align=center class='muted'>--</td><td align=center class='muted'>--</td><td align=center class='muted'>--</td><td align=center>%s</td><td align=center><span class='muted'>%s</span></td><td align=center class='muted'>--</td><td align=center>%s</td></tr>",
				evcopy, chname, chsid, agebuf );
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			evn++;
			ev = prot_event_get(evn, &age);
		}
		if (!evn) tcp_writestr(&tcpbuf, sock, "<tr><td colspan='9'>No events yet (filters are in AUTO mode and switch on by themselves when needed).</td></tr>");
		tcp_writestr(&tcpbuf, sock, "</table></div>");
	}

	// === 9. Debug Log (v1.51: movido do dashboard) ===
	{
		char dbgbuf[MAX_DBGLINE_LEN];
		tcp_writestr(&tcpbuf, sock, "<div class=stat-section style='margin:10px 0'><h3 class=stitle >Debug Log</h3><select id='dbgfilter' onchange=\"setDebugFilter(this.value);\" style='width:250px;'>");
		int sel;
		if ( (flagdebug&0xffffff)!=0 ) {
			char str[255];
			flagdebugvalue( str );
			sprintf( dbgbuf, "<option>%s</option>",str);
			tcp_writestr(&tcpbuf, sock, dbgbuf);
			sel = 0x10;
		} else sel = (flagdebug>>24);
		if (sel==DBG_ALL) tcp_writestr(&tcpbuf, sock, "<option value='ALL' selected>ALL</option>"); else tcp_writestr(&tcpbuf, sock, "<option value='ALL'>ALL</option>");
		if (sel==DBG_SERVER) tcp_writestr(&tcpbuf, sock, "<option value='SERVER' selected>SERVERS</option>"); else tcp_writestr(&tcpbuf, sock, "<option value='SERVER'>SERVERS</option>");
		if (sel==DBG_CACHE) tcp_writestr(&tcpbuf, sock, "<option value='CACHE' selected>CACHE</option>"); else tcp_writestr(&tcpbuf, sock, "<option value='CACHE'>CACHE</option>");
		if (sel==DBG_NEWCAMD) tcp_writestr(&tcpbuf, sock, "<option value='NEWCAMD' selected>PROFILES</option>"); else tcp_writestr(&tcpbuf, sock, "<option value='NEWCAMD'>PROFILES</option>");
		if (sel==DBG_MGCAMD) tcp_writestr(&tcpbuf, sock, "<option value='MGCAMD' selected>MGCAMD</option>"); else tcp_writestr(&tcpbuf, sock, "<option value='MGCAMD'>MGCAMD</option>");
		if (sel==DBG_CCCAM) tcp_writestr(&tcpbuf, sock, "<option value='CCCAM' selected>CCCAM</option>"); else tcp_writestr(&tcpbuf, sock, "<option value='CCCAM'>CCCAM</option>");
#ifdef CACHEEX
		if (sel==DBG_CACHEEX) tcp_writestr(&tcpbuf, sock, "<option value='CACHEEX' selected>CACHEEX</option>"); else tcp_writestr(&tcpbuf, sock, "<option value='CACHEEX'>CACHEEX</option>");
#endif
		if (sel==DBG_ERROR) tcp_writestr(&tcpbuf, sock, "<option value='ERROR' selected>ERROR</option>"); else tcp_writestr(&tcpbuf, sock, "<option value='ERROR'>ERROR</option>");
		tcp_writestr(&tcpbuf, sock, "</select><button type='button' id='dbgpause' class='sbutton' aria-pressed='false' onclick=\"toggleDbgPause();\" style='margin-left:10px'>Stop live log</button>&nbsp;<span id='dbgstate' style='font-size:12px;'>Live</span><div id='dbglog'><pre style=\"font-size:13px;\">");
		int current = idbgline;
		int i = current - 25;
		if (i<0) i += MAX_DBGLINES;
		do {
			sprintf( dbgbuf, "%s", dbgline[i] ); tcp_write(&tcpbuf, sock, dbgbuf, strlen(dbgbuf) );
			i++;
			if (i>=MAX_DBGLINES) i=0;
		} while (i!=current);
		tcp_writestr(&tcpbuf, sock, "</pre></div></div>");
	}

	if (get_action==0) tcp_writestr(&tcpbuf, sock, "</div></body></html>");
	tcp_flush(&tcpbuf, sock);
}

void http_send_debug(int sock, http_request *req)
{
	char http_buf[MAX_DBGLINE_LEN];
	struct tcp_buffer_data tcpbuf;

	// Action
	char *str_action = isset_get( req, "action");
	int get_action = 0;
	if (str_action) {
		if (!strcmp(str_action,"div")) get_action = 1;
		else if (!strcmp(str_action,"row")) get_action = 2;
		else if (!strcmp(str_action,"log")) get_action = 8;
		else if (!strcmp(str_action,"download")) get_action = 9;
		else if (!strcmp(str_action,"debug")) {
			get_action = 3;
			char *str_value = isset_get( req, "value");
			if (str_value) {
				if (!strcmp(str_value,"ALL")) flagdebug = getdbgflag( DBG_ALL, 0, 0);
				//else if (!strcmp(str_value,"CONFIG")) flagdebug = getdbgflag( DBG_CONFIG, 0, 0);
				else if (!strcmp(str_value,"SERVER")) flagdebug = getdbgflag( DBG_SERVER, 0, 0);
				else if (!strcmp(str_value,"CACHE")) flagdebug = getdbgflag( DBG_CACHE, 0, 0);
				else if (!strcmp(str_value,"NEWCAMD")) flagdebug = getdbgflag( DBG_NEWCAMD, 0, 0);
				else if (!strcmp(str_value,"MGCAMD")) flagdebug = getdbgflag( DBG_MGCAMD, 0, 0);
				else if (!strcmp(str_value,"CCCAM")) flagdebug = getdbgflag( DBG_CCCAM, 0, 0);
#ifdef CACHEEX
				else if (!strcmp(str_value,"CACHEEX")) flagdebug = getdbgflag( DBG_CACHEEX, 0, 0);
#endif
				//else if (!strcmp(str_value,"HTTP")) flagdebug = getdbgflag( DBG_HTTP, 0, 0);
				else if (!strcmp(str_value,"ERROR")) flagdebug = getdbgflag( DBG_ERROR, 0, 0);
				//else return;
				viewdbgflag = flagdebug;
				http_send_ok(sock);
			}
			return;
		}
		else str_action = NULL;
	}
	if (!str_action) str_action = "page";

	// Apenas o log filtrado (AJAX)
	if (get_action==8) {
		tcp_init(&tcpbuf);
		tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok) );
		tcp_writestr(&tcpbuf, sock, "<pre style=\"font-size:13px;\">");
		uint32_t fcat = viewdbgflag>>24;
		int current = idbgline;
		int i = current - 50;
		if (i<0) i += MAX_DBGLINES;
		int shown = 0;
		do {
			if ( !fcat || ((dbgflag[i]>>24)==fcat) ) {
				tcp_write(&tcpbuf, sock, dbgline[i], strlen(dbgline[i]) );
				shown++;
			}
			i++;
			if (i>=MAX_DBGLINES) i=0;
		} while (i!=current);
		if (!shown) tcp_writestr(&tcpbuf, sock, "(no entries for this filter)\n");
		tcp_writestr(&tcpbuf, sock, "</pre>");
		tcp_flush(&tcpbuf, sock);
		return;
	}

	// Download do log completo (ring buffer) como ficheiro txt
	if (get_action==9) {
		tcp_init(&tcpbuf);
		sprintf( http_buf, "HTTP/1.1 200 OK\r\nContent-Type: text/plain; charset=utf-8\r\nContent-Disposition: attachment; filename=\"multics-debug.txt\"\r\nCache-Control: no-cache, no-store, must-revalidate\r\nConnection: close\r\n\r\n");
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_writestr(&tcpbuf, sock, "========================================\n");
		tcp_writestr(&tcpbuf, sock, " MultiCS r1000 debug log (latest entries)\n");
		sprintf( http_buf, " %s\n", cfg.http.title);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_writestr(&tcpbuf, sock, "========================================\n\n");
		int current = idbgline;
		int i = current - (MAX_DBGLINES-1);
		if (i<0) i += MAX_DBGLINES;
		do {
			if (dbgline[i][0]) tcp_write(&tcpbuf, sock, dbgline[i], strlen(dbgline[i]) );
			i++;
			if (i>=MAX_DBGLINES) i=0;
		} while (i!=current);
		tcp_flush(&tcpbuf, sock);
		return;
	}

	//
	tcp_init(&tcpbuf);
	tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok) );
	if (get_action==0) {
		tcp_write(&tcpbuf, sock, http_html, strlen(http_html) );
		tcp_write(&tcpbuf, sock, http_head, strlen(http_head) );
		sprintf( http_buf, html_title, cfg.http.title, "Debug"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_write(&tcpbuf, sock, http_link, strlen(http_link) );
		tcp_write(&tcpbuf, sock, http_style, strlen(http_style) );
		// JS
		tcp_write(&tcpbuf, sock, http_javascript, strlen(http_javascript) );
        tcp_writestr(&tcpbuf, sock, "\n<script type='text/javascript'>");
		// ACTIONS REQUEST
		tcp_writestr(&tcpbuf, sock, "\nfunction imgrequest( url, el )\n{\n	var httpRequest;\n	try { httpRequest = new XMLHttpRequest(); }\n	catch (trymicrosoft) { try { httpRequest = new ActiveXObject('Msxml2.XMLHTTP'); } catch (oldermicrosoft) { try { httpRequest = new ActiveXObject('Microsoft.XMLHTTP'); } catch(failed) { httpRequest = false; } } }\n	if (!httpRequest) { alert('Your browser does not support Ajax.'); return false; }\n	if ( typeof(el)!='undefined' ) {\n		el.onclick = null;\n		el.style.opacity = '0.7';\n		httpRequest.onreadystatechange = function()\n		{\n			if (httpRequest.readyState == 4) if (httpRequest.status == 200) el.style.opacity = '0.3';\n		}\n	}\n	httpRequest.open('GET', url, true);\n	httpRequest.send(null);\n}\n");
		// UPD DIV
		char url[256];
		sprintf( url, "/debug?action=div");
		sprintf( http_buf, HTTP_UPDATE_DIV, cfg.http.autorefresh*1000, url);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		//
		tcp_writestr(&tcpbuf, sock, "\nfunction start()\n{\n	 setautorefresh(autorefresh);\n}");
		tcp_writestr(&tcpbuf, sock, "\n</script>\n");
		tcp_write(&tcpbuf, sock, http_head_, strlen(http_head_) );
		tcp_writestr(&tcpbuf, sock, "<body onload=\"start();\">");
		tcp_write_menu(&tcpbuf, sock,PAGE_DEBUG);
		// DIV
		tcp_writestr(&tcpbuf, sock, "<div id='mainDiv'>");
	}

	if (!cfg.http.show.nodebug) {
		tcp_writestr(&tcpbuf, sock, "<br>\n<fieldset><legend> Debug: <select id='dbgfilter' onchange=\"setDebugFilter(this.value);\" style='width:250px;'>");
		int sel;
		if ( (flagdebug&0xffffff)!=0 ) {
			char str[255];
			flagdebugvalue( str );
			sprintf( http_buf, "<option>%s</option>",str);
			tcp_writestr(&tcpbuf, sock, http_buf);
			sel = 0x10;
		} else sel = (flagdebug>>24);
		if (sel==DBG_ALL) tcp_writestr(&tcpbuf, sock, "<option value='ALL' selected>ALL</option>"); else tcp_writestr(&tcpbuf, sock, "<option value='ALL'>ALL</option>");
		if (sel==DBG_SERVER) tcp_writestr(&tcpbuf, sock, "<option value='SERVER' selected>SERVERS</option>"); else tcp_writestr(&tcpbuf, sock, "<option value='SERVER'>SERVERS</option>");
		if (sel==DBG_CACHE) tcp_writestr(&tcpbuf, sock, "<option value='CACHE' selected>CACHE</option>"); else tcp_writestr(&tcpbuf, sock, "<option value='CACHE'>CACHE</option>"); 
		if (sel==DBG_NEWCAMD) tcp_writestr(&tcpbuf, sock, "<option value='NEWCAMD' selected>PROFILES</option>"); else tcp_writestr(&tcpbuf, sock, "<option value='NEWCAMD'>PROFILES</option>");
		if (sel==DBG_MGCAMD) tcp_writestr(&tcpbuf, sock, "<option value='MGCAMD' selected>MGCAMD</option>"); else tcp_writestr(&tcpbuf, sock, "<option value='MGCAMD'>MGCAMD</option>"); 
		if (sel==DBG_CCCAM) tcp_writestr(&tcpbuf, sock, "<option value='CCCAM' selected>CCCAM</option>"); else tcp_writestr(&tcpbuf, sock, "<option value='CCCAM'>CCCAM</option>");
#ifdef CACHEEX
		if (sel==DBG_CACHEEX) tcp_writestr(&tcpbuf, sock, "<option value='CACHEEX' selected>CACHEEX</option>"); else tcp_writestr(&tcpbuf, sock, "<option value='CACHEEX'>CACHEEX</option>"); 
#endif
		if (sel==DBG_ERROR) tcp_writestr(&tcpbuf, sock, "<option value='ERROR' selected>ERROR</option>"); else tcp_writestr(&tcpbuf, sock, "<option value='ERROR'>ERROR</option>");
		tcp_writestr(&tcpbuf, sock, "</select><button type='button' id='dbgpause' class='sbutton' aria-pressed='false' onclick=\"toggleDbgPause();\" style='margin-left:10px'>Stop live log</button>&nbsp;<span id='dbgstate' style='font-size:12px;'>Live</span></legend>\n");
		tcp_writestr(&tcpbuf, sock, "<div id='dbglog'>");
		sprintf( http_buf, "<pre style=\"font-size:13px;\">"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		int current = idbgline;
		int i = current - 50;
		if (i<0) i += MAX_DBGLINES;
		do {
			sprintf( http_buf, "%s", dbgline[i] ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			i++;
			if (i>=MAX_DBGLINES) i=0;
		} while (i!=current);
		sprintf( http_buf, "</pre></div><br><a class='sbutton' href='/debug?action=download'>Download Log (txt)</a>&nbsp;<span style='font-size:11px;'>saves the last %d log entries to a file named multics-debug.txt</span></fieldset>", MAX_DBGLINES); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}

	// Paths (binario + ficheiros de config) - diagnostico
	{
		tcp_writestr(&tcpbuf, sock, "<br><fieldset><legend>Paths</legend><pre style=\"font-size:12px;\">");
		char selfexe[512];
		int n = readlink("/proc/self/exe", selfexe, sizeof(selfexe)-1);
		if (n>0) selfexe[n] = 0; else strcpy(selfexe, "?");
		sprintf( http_buf, "Binary: %s\n", selfexe);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		struct filename_data *pfs = cfg.files;
		int pfi = 0;
		while (pfs) {
			sprintf( http_buf, "  [%d] %s%s\n", pfi, pfs->name, pfs->nowatch?" (no-watch)":"");
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			pfi++;
			pfs = pfs->next;
		}
		sprintf( http_buf, "STYLESHEET: %s\nBLOCKEDIP: %s\nLITE FILE: %s\n", cfg.stylesheet_file[0]?cfg.stylesheet_file:"(none)", cfg.blockedip_file[0]?cfg.blockedip_file:"(none)", cfg.lite_file[0]?cfg.lite_file:"(none)");
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_writestr(&tcpbuf, sock, "</pre></fieldset>");
	}

	if (get_action==0) {
		tcp_writestr(&tcpbuf, sock, "</div></body></html>");
	}
	tcp_flush(&tcpbuf, sock);
}

void http_send_redirect(int sock, char *location)
{
	char http_buf[512];
	struct tcp_buffer_data tcpbuf;
	tcp_init(&tcpbuf);
	sprintf( http_buf, "HTTP/1.1 302 Found\r\nLocation: %s\r\nCache-Control: no-cache, no-store, must-revalidate\r\nConnection: close\r\n\r\n", location);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	tcp_flush(&tcpbuf, sock);
}

// ---------------- HTTP SESSIONS (login) ----------------
#define HTTP_MAX_SESSIONS 64
struct http_session_data {
	char token[33];
	uint32_t expire;
};
static struct http_session_data http_sessions[HTTP_MAX_SESSIONS];
static int http_session_count = 0;
static pthread_mutex_t http_session_mutex = PTHREAD_MUTEX_INITIALIZER;

// SESSOES PERSISTENTES: sobrevivem a restarts (o browser nao volta ao login)
#define HTTP_SESSION_FILE "/var/tmp/multics.sessions"
static int http_sessions_loaded = 0;

static void http_session_load(void)
{
	if (http_sessions_loaded) return;
	http_sessions_loaded = 1;
	FILE *fp = fopen(HTTP_SESSION_FILE, "r");
	if (!fp) return;
	time_t now = time(NULL);
	uint32_t ticks = (uint32_t)GetTickCount();
	char tok[40];
	long long exp;
	while ( fscanf(fp, "%39s %lld", tok, &exp)==2 ) {
		long long remain = exp - (long long)now;
		if ( (remain<=0) || (remain>86400) ) continue;
		int i;
		for (i=0; i<HTTP_MAX_SESSIONS; i++) {
			if (!http_sessions[i].token[0]) {
				strncpy(http_sessions[i].token, tok, sizeof(http_sessions[i].token)-1);
				http_sessions[i].token[sizeof(http_sessions[i].token)-1] = 0;
				http_sessions[i].expire = ticks + (uint32_t)(remain*1000);
				http_session_count++;
				break;
			}
		}
	}
	fclose(fp);
}

static void http_session_save(void)
{
	FILE *fp = fopen(HTTP_SESSION_FILE ".tmp", "w");
	if (!fp) return;
	time_t now = time(NULL);
	uint32_t ticks = (uint32_t)GetTickCount();
	int i;
	for (i=0; i<HTTP_MAX_SESSIONS; i++) {
		if (http_sessions[i].token[0] && (http_sessions[i].expire>ticks)) {
			long long exp = (long long)now + (long long)(http_sessions[i].expire-ticks)/1000;
			fprintf(fp, "%s %lld\n", http_sessions[i].token, exp);
		}
	}
	fclose(fp);
	rename(HTTP_SESSION_FILE ".tmp", HTTP_SESSION_FILE);
}

static char *http_session_new()
{
	static char token[33];
	uint32_t t = (uint32_t)GetTickCount();
	int i;
	for (i=0; i<32; i++) {
		t = t*1103515245 + 12345 + rand();
		token[i] = "0123456789abcdef"[(t>>16)&0xf];
	}
	token[32] = 0;
	pthread_mutex_lock(&http_session_mutex);
	if (http_session_count>=HTTP_MAX_SESSIONS) {
		// apaga a sessao mais antiga
		int oldest = 0;
		for (i=1; i<HTTP_MAX_SESSIONS; i++)
			if (http_sessions[i].expire < http_sessions[oldest].expire) oldest = i;
		memset(&http_sessions[oldest], 0, sizeof(struct http_session_data));
		http_session_count--;
	}
	for (i=0; i<HTTP_MAX_SESSIONS; i++) {
		if (!http_sessions[i].token[0]) {
			strcpy(http_sessions[i].token, token);
			http_sessions[i].expire = (uint32_t)GetTickCount() + 86400000; // 24h
			http_session_count++;
			break;
		}
	}
	http_session_save();
	pthread_mutex_unlock(&http_session_mutex);
	return token;
}

static int http_session_check(const char *token)
{
	if (!token || !token[0]) return 0;
	int ok = 0;
	uint32_t ticks = (uint32_t)GetTickCount();
	pthread_mutex_lock(&http_session_mutex);
	http_session_load();
	int i;
	for (i=0; i<HTTP_MAX_SESSIONS; i++) {
		if (http_sessions[i].token[0] && !strcmp(http_sessions[i].token, token)) {
			if (http_sessions[i].expire > ticks) ok = 1;
			else { memset(&http_sessions[i], 0, sizeof(struct http_session_data)); http_session_count--; http_session_save(); }
			break;
		}
	}
	pthread_mutex_unlock(&http_session_mutex);
	return ok;
}

static void http_session_del(const char *token)
{
	if (!token || !token[0]) return;
	pthread_mutex_lock(&http_session_mutex);
	int i;
	for (i=0; i<HTTP_MAX_SESSIONS; i++) {
		if (http_sessions[i].token[0] && !strcmp(http_sessions[i].token, token)) {
			memset(&http_sessions[i], 0, sizeof(struct http_session_data));
			http_session_count--;
			http_session_save();
			break;
		}
	}
	pthread_mutex_unlock(&http_session_mutex);
}

// termina TODAS as sessoes (usado no botao da GUI e quando a password muda)
void http_session_clearall(void)
{
	pthread_mutex_lock(&http_session_mutex);
	memset(http_sessions, 0, sizeof(http_sessions));
	http_session_count = 0;
	http_session_save();
	pthread_mutex_unlock(&http_session_mutex);
}

static char *http_get_cookie(http_request *req, const char *name)
{
	int i;
	for (i=0; i<req->hdrcount; i++) {
		if (!strncmp(req->headers[i].name, "Cookie", 255)) {
			char *p = strstr(req->headers[i].value, name);
			if (p) {
				p += strlen(name);
				while (*p=='='||*p==' ') p++;
				static char val[64];
				int n = 0;
				while (*p && *p!=';' && *p!=' ' && n<63) val[n++] = *p++;
				val[n] = 0;
				return val;
			}
		}
	}
	return NULL;
}

// ---------------- LOGIN GUARD (brute-force) ----------------
// N falhas de login do mesmo IP -> bloqueio temporario (defaults: 5 falhas / 30s)
// + throttle global: rajada de IPs distintos a falhar -> abrandar todos
#define LOGIN_GUARD_MAX 64
struct login_guard_data {
	uint32_t ip;
	int fails;
	time_t lockuntil;
};
static struct login_guard_data login_guard[LOGIN_GUARD_MAX];
static pthread_mutex_t login_guard_mutex = PTHREAD_MUTEX_INITIALIZER;
static time_t login_guard_lastburst = 0;
static int login_guard_burstips = 0;

// 1 = IP bloqueado (e a tabela e varrida de entradas expiradas)
static int login_guard_check(uint32_t ip)
{
	int locked = 0;
	time_t now = time(NULL);
	pthread_mutex_lock(&login_guard_mutex);
	int i;
	for (i=0; i<LOGIN_GUARD_MAX; i++) {
		if (!login_guard[i].ip) continue;
		if ( (login_guard[i].lockuntil>0) && (now >= login_guard[i].lockuntil) ) {
			memset(&login_guard[i], 0, sizeof(struct login_guard_data)); // expirou
			continue;
		}
		if ( (login_guard[i].ip==ip) && (login_guard[i].lockuntil>0) && (now < login_guard[i].lockuntil) ) locked = 1;
	}
	pthread_mutex_unlock(&login_guard_mutex);
	return locked;
}

static void login_guard_fail(uint32_t ip)
{
	time_t now = time(NULL);
	pthread_mutex_lock(&login_guard_mutex);
	// throttle global: 10 IPs distintos a falhar em 10s -> abrandar todos
	if ( (now - login_guard_lastburst) > 10 ) {
		login_guard_lastburst = now;
		login_guard_burstips = 0;
	}
	int known = 0;
	int i, freei = -1;
	for (i=0; i<LOGIN_GUARD_MAX; i++) {
		if (!login_guard[i].ip) { if (freei<0) freei = i; continue; }
		if (login_guard[i].ip==ip) {
			known = 1;
			login_guard[i].fails++;
			if (login_guard[i].fails >= cfg.http.loginfails) {
				login_guard[i].fails = 0;
				login_guard[i].lockuntil = now + cfg.http.locktime;
				mlogf(LOGINFO,DBG_HTTP," http: login guard - ip %s bloqueado %ds\n", (char*)ip2string(ip), cfg.http.locktime);
			}
			break;
		}
	}
	if (!known && (freei>=0)) {
		login_guard[freei].ip = ip;
		login_guard[freei].fails = 1;
		login_guard[freei].lockuntil = 0;
		login_guard_burstips++;
	}
	pthread_mutex_unlock(&login_guard_mutex);
	if ( (now - login_guard_lastburst) <= 10 ) {
		if (login_guard_burstips >= 10) { usleep(1500000); } // rajada: abranda 1.5s
	}
}

static void login_guard_clear(uint32_t ip)
{
	pthread_mutex_lock(&login_guard_mutex);
	int i;
	for (i=0; i<LOGIN_GUARD_MAX; i++) {
		if (login_guard[i].ip==ip) {
			memset(&login_guard[i], 0, sizeof(struct login_guard_data));
			break;
		}
	}
	pthread_mutex_unlock(&login_guard_mutex);
}

void http_send_login(int sock, http_request *req, int error){
	char http_buf[4096];
	struct tcp_buffer_data tcpbuf;
	tcp_init(&tcpbuf);
	tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok) );
	tcp_write(&tcpbuf, sock, http_html, strlen(http_html) );
	tcp_write(&tcpbuf, sock, http_head, strlen(http_head) );
	sprintf( http_buf, "<TITLE>Login - %s</TITLE>\n", cfg.http.title);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	tcp_writestr(&tcpbuf, sock, "<style>");
	tcp_write(&tcpbuf, sock, style_css, strlen(style_css) );
	tcp_writestr(&tcpbuf, sock, "</style>");
	tcp_write(&tcpbuf, sock, http_javascript, strlen(http_javascript) );
	tcp_write(&tcpbuf, sock, http_head_, strlen(http_head_) );
	tcp_writestr(&tcpbuf, sock, "<body><div class='login-page'><div class='login-box'>");
	tcp_writestr(&tcpbuf, sock, "<span class='brand'>MultiCS r1000</span>");
	tcp_writestr(&tcpbuf, sock, "<span class='brand-by'>by Sharillas</span>");
	tcp_writestr(&tcpbuf, sock, "<form method='POST' action='/login'>");
	tcp_writestr(&tcpbuf, sock, "<input type='text' name='user' placeholder='User' aria-label='User' autocomplete='username' autofocus>");
	tcp_writestr(&tcpbuf, sock, "<input type='password' name='pass' placeholder='Password' aria-label='Password' autocomplete='current-password'>");
	tcp_writestr(&tcpbuf, sock, "<input type='submit' value='Sign in'>");
	tcp_writestr(&tcpbuf, sock, "</form>");
	if (error==1) tcp_writestr(&tcpbuf, sock, "<div class='login-error'>Invalid user or password</div>");
	else if (error==2) tcp_writestr(&tcpbuf, sock, "<div class='login-error'>Too many failed attempts. Try again later.</div>");
	tcp_writestr(&tcpbuf, sock, "</div></div></body></html>");
	tcp_flush(&tcpbuf, sock);
}

void http_login_submit(int sock, http_request *req)
{
	if (req->dbf.data) explode_post(req, req->dbf.data);
	char user[256] = "", pass[256] = "";
	int i;
	for (i=0; i<req->postcount; i++) {
		if (!strcmp(req->postlist[i].name, "user")) strcpy(user, req->postlist[i].value);
		else if (!strcmp(req->postlist[i].name, "pass")) strcpy(pass, req->postlist[i].value);
	}
	// login guard: IP bloqueado? nem verifica a password
	if ( login_guard_check(req->ip) ) {
		mlogf(LOGINFO,DBG_HTTP," http: login guard - ip %s bloqueado, pedido rejeitado\n", (char*)ip2string(req->ip));
		http_send_login(sock, req, 2);
		return;
	}
	if (user[0] && !strcmp(user, cfg.http.user) && !strcmp(pass, cfg.http.pass)) {
		login_guard_clear(req->ip);
		char *token = http_session_new();
		char http_buf[512];
		struct tcp_buffer_data tcpbuf;
		tcp_init(&tcpbuf);
		sprintf( http_buf, "HTTP/1.1 302 Found\r\nSet-Cookie: multics_session=%s; Path=/; HttpOnly; SameSite=Lax; Max-Age=86400\r\nCache-Control: no-cache, no-store, must-revalidate\r\nLocation: /dashboard\r\nConnection: close\r\n\r\n", token);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_flush(&tcpbuf, sock);
		mlogf(LOGINFO,DBG_HTTP," http: login successful for user '%s'\n", user);
	}
	else {
		login_guard_fail(req->ip);
		mlogf(LOGINFO,DBG_HTTP," http: login failed for user '%s' from ip %s\n", user, (char*)ip2string(req->ip));
		http_send_login(sock, req, 1);
	}
}

void http_logout(int sock, http_request *req)
{
	char *token = http_get_cookie(req, "multics_session");
	if (token) http_session_del(token);
	char http_buf[512];
	struct tcp_buffer_data tcpbuf;
	tcp_init(&tcpbuf);
	sprintf( http_buf, "HTTP/1.1 302 Found\r\nSet-Cookie: multics_session=; Path=/; HttpOnly; SameSite=Lax; Max-Age=0\r\nLocation: /login\r\nConnection: close\r\n\r\n");
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	tcp_flush(&tcpbuf, sock);
}

static int find_tool(const char *name, char *out, int outsz);
static void resolve_cfg_path(const char *name, char *out, int outsz);

void http_send_iptables(int sock, http_request *req)
{
	char http_buf[2048];
	struct tcp_buffer_data tcpbuf;

	// ===== ACTIONS =====
	char *str_action = isset_get( req, "action");
	int get_action = 0;
	if (str_action) {
		if (!strcmp(str_action,"block")) {
			char *ip = isset_get( req, "ip");
			if (ip && ip[0]) {
				uint32_t ipv4 = inet_addr(ip);
				if (ipv4!=INADDR_NONE) ipblock_add(ipv4);
			}
			http_send_redirect(sock, "/iptables");
			return;
		}
		else if (!strcmp(str_action,"unblock")) {
			char *ip = isset_get( req, "ip");
			if (ip && ip[0]) {
				uint32_t ipv4 = inet_addr(ip);
				if (ipv4!=INADDR_NONE) ipblock_del(ipv4);
			}
			http_send_redirect(sock, "/iptables");
			return;
		}
		else if (!strcmp(str_action,"div")) get_action = 1;
	}

	// ===== PAGE =====
	tcp_init(&tcpbuf);
	tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok) );
	if (get_action==0) {
		tcp_write(&tcpbuf, sock, http_html, strlen(http_html) );
		tcp_write(&tcpbuf, sock, http_head, strlen(http_head) );
		sprintf( http_buf, html_title, cfg.http.title, "Iptables"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_write(&tcpbuf, sock, http_link, strlen(http_link) );
		tcp_write(&tcpbuf, sock, http_style, strlen(http_style) );
		tcp_write(&tcpbuf, sock, http_javascript, strlen(http_javascript) );
		tcp_writestr(&tcpbuf, sock, "\n<script type='text/javascript'>");
		// UPD DIV (v1.70.0: faltava - "/iptables" nao tinha autorefresh funcional, JS error setautorefresh is not defined)
		{
			char url[256];
			sprintf( url, "/iptables?action=div");
			sprintf( http_buf, HTTP_UPDATE_DIV, cfg.http.autorefresh*1000, url);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		}
		tcp_writestr(&tcpbuf, sock, "\nfunction start()\n{\n	 setautorefresh(autorefresh);\n}");
		tcp_writestr(&tcpbuf, sock, "\n</script>\n");
		tcp_write(&tcpbuf, sock, http_head_, strlen(http_head_) );
		tcp_writestr(&tcpbuf, sock, "<body onload=\"start();\">");
		tcp_write_menu(&tcpbuf, sock, PAGE_IPTABLES);
		tcp_writestr(&tcpbuf, sock, "<div id='mainDiv'>");
	}

	// Form bloquear IP
	tcp_writestr(&tcpbuf, sock, "<div class=stat-section style='margin:10px 0'>");
	tcp_writestr(&tcpbuf, sock, "<h3 class=stitle >Block IP</h3><div class=stat-value><form method='GET' action='/iptables'><input type='hidden' name='action' value='block'>IP Address: <input type='text' name='ip' placeholder='192.168.1.100' style='width:200px;margin-right:8px'><input type='submit' value='Block IP'></form></div>");
	tcp_writestr(&tcpbuf, sock, "</div>");

	// Tabela de IPs bloqueados
	sprintf( http_buf, "<div class=stat-section style='margin:10px 0'><h3 class=stitle >Blocked IPs (%d)</h3>", ipblock_count);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	if (cfg.blockedip_file[0]) {
		sprintf( http_buf, "<div class=stat-value>File: <b>%s</b><br></div>", cfg.blockedip_file);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
	tcp_writestr(&tcpbuf, sock, "<table class=maintable><tr><th>IP</th><th>Country</th><th>Blocked since</th><th>Actions</th></tr>");
	int i;
	for (i=0; i<ipblock_count; i++) {
		char *p = getcountrycodebyip(ipblock_list[i].ip);
		char country[64] = "-";
		if (p) {
			char *n = getcountryname(p);
			snprintf(country, sizeof(country), "<img src='/flag_%s.gif' title='%s'> %s", p, n?n:p, p);
		}
		uint32_t blk = (GetTickCount()-ipblock_list[i].time)/1000;
		sprintf( http_buf, "<tr><td>%s</td><td>%s</td><td>%02ud %02d:%02d:%02d</td><td><a href='/iptables?action=unblock&ip=%s' class='btn-del'>Unblock</a></td></tr>",
			(char*)ip2string(ipblock_list[i].ip), country,
			blk/(3600*24), (blk/3600)%24, (blk/60)%60, blk%60,
			(char*)ip2string(ipblock_list[i].ip));
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
	if (!ipblock_count)
		tcp_writestr(&tcpbuf, sock, "<tr><td colspan=4 style='text-align:center;color:var(--pmuted)'>No blocked IPs</td></tr>");
	tcp_writestr(&tcpbuf, sock, "</table></div>");

	if (get_action==0) tcp_writestr(&tcpbuf, sock, "</div></body></html>");
	tcp_flush(&tcpbuf, sock);
}

void http_send_restart(int sock, http_request *req)
{	char http_buf[2048];
	struct tcp_buffer_data tcpbuf;
	tcp_init(&tcpbuf);
	tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok) );
	tcp_write(&tcpbuf, sock, http_html, strlen(http_html) );
	tcp_write(&tcpbuf, sock, http_head, strlen(http_head) );
	sprintf( http_buf, html_title, cfg.http.title, "Restarting"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	tcp_write(&tcpbuf, sock, http_link, strlen(http_link) );
	// CSS e tema inline (a pagina sobrevive ao restart sem pedidos externos)
	tcp_writestr(&tcpbuf, sock, "<style>");
	tcp_write(&tcpbuf, sock, style_css, strlen(style_css) );
	tcp_writestr(&tcpbuf, sock, "</style>");
	tcp_writestr(&tcpbuf, sock, "<script>var t='light';try{t=localStorage.getItem('theme')||'light';}catch(e){}if(t==='light'){document.documentElement.classList.add('light-mode');}else{document.documentElement.classList.remove('light-mode');}</script>");
	tcp_write(&tcpbuf, sock, http_head_, strlen(http_head_) );
	tcp_writestr(&tcpbuf, sock, "<body onload=\"start();\">");
	tcp_write_menu(&tcpbuf, sock,PAGE_RESTART);
	tcp_writestr(&tcpbuf, sock, "<div id='mainDiv'>");
	sprintf( http_buf, "<div class='stat-section'><h3 class='stitle'>Restart</h3><div class='stat-value'><script type=\"text/JavaScript\"><!--\nsetTimeout(\"location.href = '/dashboard';\",8000);\n--></script>\n<h3>Restarting %s<br>Please Wait...</h3></div></div>", cfg.http.title);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	tcp_writestr(&tcpbuf, sock, "</div></body></html>");
	tcp_flush(&tcpbuf, sock);
	flag_debugfile = 1;
	mlogf(LOGINFO, 0 , " Restart: from http server\n");
	prg.restart = 1;
}


///////////////////////////////////////////////////////////////////////////////
// SERVERS
///////////////////////////////////////////////////////////////////////////////

int srv_cardcount(struct server_data *srv, int uphops)
{
	int count=0;
	struct cs_card_data *card = srv->card;
	while (card) {
		if ( (uphops==-1) 
#ifdef CCCAM_CLI
			|| (card->uphops==uphops)
#endif
		) count++;
		card = card->next;
	}
	return count;
}



char *providerID( unsigned short caid, unsigned int provid )
{
	unsigned int caprovid = (caid<<16) | provid;
	struct providers_data *prov = cfg.providers;
	while (prov) {
		if (prov->caprovid==caprovid) return prov->name;
		prov = prov->next;
	}
	return NULL;
}

// nome do pacote/operadora por CAID (posicao + pais) - coluna Cards
char *caid_pkg_name( unsigned short caid );
// renderiza os providers de um card: idents dos perfis + [Perfil] e os
// idents fora dos perfis (o caller envolve numa div com scroll para nunca
// desformatar a tabela)
static void card_groups_html(struct cs_card_data *card, char *out, int outsz)
{
	int i, k, shown = 0;
	struct cardserver_data *cs = cfg.cardserver;
	while (cs) {
		if (cs->card.caid != card->caid) { cs = cs->next; continue; }
		char provs[768] = "";
		int first = 1, cnt = 0;
		for (i=0; i<card->nbprov; i++) {
			int in = 0;
			for (k=0; k<cs->card.nbprov; k++)
				if (cs->card.prov[k].id==card->prov[i]) { in = 1; break; }
			if (!in) continue;
			char *pn = providerID(card->caid, card->prov[i]);
			char t2[220];
			if (pn) snprintf(t2, sizeof(t2), "%s<span class='cardchip chip-%04x'>%06x</span> <span class='prov'>%s</span>", first?"":"<br>", card->caid, card->prov[i], pn);
			else snprintf(t2, sizeof(t2), "%s<span class='cardchip chip-%04x'>%06x</span>", first?"":"<br>", card->caid, card->prov[i]);
			if ( (strlen(provs)+strlen(t2)) < (sizeof(provs)-4) ) { strcat(provs, t2); first = 0; cnt++; }
		}
		if (cnt) {
			char line[1024];
			snprintf(line, sizeof(line), "<b>%04x [%s]:</b><br>%s", card->caid, cs->name, provs);
			if ( (strlen(out)+strlen(line)) < (outsz-24) ) strcat(out, line);
			shown += cnt;
		}
		cs = cs->next;
	}
	{
		char provs[768] = "";
		int first = 1, cnt2 = 0;
		for (i=0; i<card->nbprov; i++) {
			int in = 0;
			struct cardserver_data *cs2 = cfg.cardserver;
			while (cs2) {
				if (cs2->card.caid==card->caid)
					for (k=0; k<cs2->card.nbprov; k++)
						if (cs2->card.prov[k].id==card->prov[i]) { in = 1; break; }
				if (in) break;
				cs2 = cs2->next;
			}
			if (in) continue;
			char *pn = providerID(card->caid, card->prov[i]);
			char t2[220];
			if (pn) snprintf(t2, sizeof(t2), "%s<span class='cardchip'>%06x</span> <span class='prov'>%s</span>", first?"":"<br>", card->prov[i], pn);
			else snprintf(t2, sizeof(t2), "%s<span class='cardchip'>%06x</span>", first?"":"<br>", card->prov[i]);
			if ( (strlen(provs)+strlen(t2)) < (sizeof(provs)-4) ) { strcat(provs, t2); first = 0; cnt2++; }
		}
		if (cnt2) {
			char line[1024];
			snprintf(line, sizeof(line), "<font style='font-size:9px;color:var(--pmuted)'>outside profiles:</font><br>%s", provs);
			if ( (strlen(out)+strlen(line)) < (outsz-24) ) strcat(out, line);
		}
		if (!shown && !cnt2) {
			char line[300];
			char *pkg = caid_pkg_name(card->caid);
			snprintf(line, sizeof(line), "<b>%04x:</b> %s", card->caid, pkg?pkg:"");
			strncat(out, line, outsz-16);
		}
	}
}

static struct { unsigned short caid; char *name; } caid_pkg_table[] = {
	{ 0x1814, "MEO ID (30W Portugal)" },
	{ 0x1813, "Canal+ Pol???nia nc+ (13E)" },
	{ 0x1802, "NOS ID (30W Portugal)" },
	{ 0x1880, "Digi TV (0.8W Hungria)" },
	{ 0x1810, "Movistar+ (19.2E Espanha)" },
	{ 0x1830, "HD+ HD01 (19.2E Alemanha)" },
	{ 0x1843, "HD+ HD02 (19.2E Alemanha)" },
	{ 0x1860, "HD+ HD03 (19.2E Alemanha)" },
	{ 0x186A, "HD+ HD04 (19.2E Alemanha)" },
	{ 0x188A, "HD+ HD05 (19.2E Alemanha)" },
	{ 0x098C, "Sky DE (19.2E Alemanha)" },
	{ 0x098D, "Sky DE (19.2E Alemanha)" },
	{ 0x1818, "TNT SAT (19.2E Franca)" },
	{ 0x1817, "Canal Digitaal NL (19.2E)" },
	{ 0x181D, "TV Vlaanderen (19.2E Belgica)" },
	{ 0x0D95, "ORF Digital (19.2E Austria)" },
	{ 0x0D96, "Skylink (23.5E)" },
	{ 0x0648, "ORF Digital (19.2E Austria)" },
	{ 0x0650, "ORF Digital (19.2E Austria)" },
	{ 0x1702, "BetaDigital (19.2E Alemanha)" },
	{ 0x1722, "BetaDigital (19.2E Alemanha)" },
	{ 0x1811, "Canal+ France (19.2E Franca)" },
	{ 0x0500, "Viaccess/TNTSAT (19.2E Franca)" },
	{ 0x0963, "Sky UK (28.2E Reino Unido)" },
	{ 0x0960, "Sky UK (28.2E Reino Unido)" },
	{ 0x0961, "Sky UK (28.2E Reino Unido)" },
	{ 0x0B00, "M7 Group (13E)" },
	{ 0x0B01, "NC+ Conax (13E Polonia)" },
	{ 0x1870, "Polsat Box (13E Polonia)" },
	{ 0x0B02, "Focus Sat (0.8W Romenia)" },
	{ 0x1884, "Canal+ Pol???nia (13E Polonia)" },
	{ 0x0100, "SECA/Mediaguard (13E)" },
	{ 0x1803, "Polsat Box (13E Polonia)" },
	{ 0x1861, "Polsat Box (13E Polonia)" },
	{ 0x186C, "Polsat Box (13E Polonia)" },
	{ 0x0604, "Nova (13E Grecia)" },
	{ 0x0699, "Nova (13E Grecia)" },
	{ 0x4A70, "KABELIO (13E Suica)" },
	{ 0x4AFC, "SSR/SRG (13E Suica)" },
	{ 0x183D, "TivuSat/RAI (13E Italia)" },
	{ 0x183E, "TivuSat/RAI (13E Italia)" },
	{ 0x0919, "Sky Italia (13E Italia)" },
	{ 0x093B, "Sky Italia (13E Italia)" },
	{ 0x09CD, "Sky Italia (13E Italia)" },
	{ 0x09BD, "Vivacom (13E Bulgaria)" },
	{ 0x1880, "Digi TV (0.8W Hungria)" },
	{ 0x0624, "Skylink (23.5E) / Austriasat-Canal+ AT (19.2E)" },
	{ 0x090F, "Viasat (4.8E)" },
	{ 0x093E, "Viasat (4.8E)" },
	{ 0x1887, "HD+ Astra (19.2E Alemanha)" },
	{ 0x1819, "NAGRA (Europa)" },
	{ 0x4AEE, "Bulsatcom (1.9E Bulgaria)" },
	{ 0x0D00, "Cryptoworks/Turksat (42E)" },
	{ 0, NULL }
};

char *caid_pkg_name( unsigned short caid )
{
	int i;
	for (i=0; caid_pkg_table[i].caid; i++) {
		if (caid_pkg_table[i].caid==caid) return caid_pkg_table[i].name;
	}
	return NULL;
}

void getservercells(struct server_data *srv, char cell[16][2048] )
{
	char temp[2048];
	unsigned int ticks = GetTickCount();
	uint32_t d;
	int i;
	for (i=0; i<16; i++) cell[i][0] = 0;

	// [0] READER: ponto de estado + nome + versao
	{
		const char *dotc = "o";
		if (srv->connection.status>0) {
			int n = srv->ecmnb ? (srv->ecmok*100)/srv->ecmnb : 0;
			dotc = n>=90 ? "g" : (n>=60 ? "a" : "r");
		}
		else if (srv->flags&FLAG_DISABLE) dotc = "r";
		// fix v1.70.10: quando o servidor nao tem "name" configurado, mostrava sempre "-" em
		// vez de cair para o host (ip/hostname usado na ligacao) -- agora mostra o name se
		// configurado, senao o host, e so' "-" se nenhum dos dois existir (nunca deveria acontecer).
		sprintf( cell[0],"<span class='dot %s'></span><a href=\"/server?id=%d\">%s</a>", dotc, srv->id, srv->name[0]?srv->name:(srv->host->name[0]?srv->host->name:"-"));
		if (srv->type==TYPE_NEWCAMD) {
			if (srv->progname && srv->progname[0]) {
				if (srv->version[0]) sprintf( temp,"<br><span class='muted' style='font-size:11px'>%s %s</span>", srv->progname, srv->version);
				else sprintf( temp,"<br><span class='muted' style='font-size:11px'>%s</span>", srv->progname);
			}
			else sprintf( temp,"<br><span class='muted' style='font-size:11px'>Newcamd</span>");
		}
		else if (srv->type==TYPE_CCCAM) {
			if (srv->version[0]) sprintf( temp,"<br><span class='muted' style='font-size:11px'>CCcam %s</span>", srv->version);
			else sprintf( temp,"<br><span class='muted' style='font-size:11px'>CCcam</span>");
#ifdef CACHEEX
			if (srv->cacheex_mode) strcat( temp," <span class='muted' style='font-size:11px'>CEX</span>");
#endif
		}
		else if (srv->type==TYPE_MGCAMD) sprintf( temp,"<br><span class='muted' style='font-size:11px'>Mgcamd</span>");
		else if (srv->type==TYPE_CS378X) sprintf( temp,"<br><span class='muted' style='font-size:11px'>CS378X (TCP)</span>");
		else if (srv->type==TYPE_CAMD35) sprintf( temp,"<br><span class='muted' style='font-size:11px'>CAMD35 (UDP)</span>");
		else sprintf( temp,"<br><span class='muted' style='font-size:11px'>?</span>");
		if (srv->type==TYPE_CS378X || srv->type==TYPE_CAMD35) {
			strcat( temp, srv->cacheex_mode==3?" <span class='muted' style='font-size:11px'>mode 3</span>":" <span class='muted' style='font-size:11px'>mode 2</span>");
		}
		strcat( cell[0], temp );
	}

	// [1] IP + pais
	{
		char *p = getcountrycodebyip(srv->host->ip);
		if (p) sprintf( cell[1],"<img src='/flag_%s.gif' title='%s'> <span class='mono'>%s</span>", p, getcountryname(p), (char*)ip2string(srv->host->ip) );
		else sprintf( cell[1],"<span class='mono'>%s</span>",(char*)ip2string(srv->host->ip));
	}

	// [2] PORTA
	sprintf( cell[2],"<span class='mono'>%d</span>", srv->port);

	// [3] TIME (ligado ha / estado)
	if (srv->connection.status>0) {
		d = (ticks-srv->connection.time)/1000;
		if (d<60) sprintf( cell[3],"%us", d);
		else if (d<3600) sprintf( cell[3],"%um %02us", d/60, d%60);
		else if (d<86400) sprintf( cell[3],"%uh %02um", d/3600, (d/60)%60);
		else sprintf( cell[3],"%dd %02uh", d/86400, (d/3600)%24);
		if (srv->busy) strcpy( cell[14], "busy"); else strcpy( cell[14], "online");
	}
	else {
		if (srv->flags&FLAG_DELETE) strcpy( cell[3],"Removed");
		else if (srv->flags&FLAG_EXPIRED) strcpy( cell[3],"Expired");
		else if (srv->flags&FLAG_DISABLE) strcpy( cell[3],"Disabled");
		else strcpy( cell[3],"offline");
		strcpy( cell[14], "offline");
	}

	// [4] ECM OK (contagem)
	sprintf( cell[4],"%d", srv->ecmok);

	// [5] TOTAL % (barra sobre o total)
	getstatcell( srv->ecmok, srv->ecmnb, cell[5] );

	// [6] HEALTH
	{
		int henabled = 0;
		int hscore = srv_healthscore_gui(srv, &henabled);
		if (!henabled) strcpy( cell[6], "--");
		else sprintf( cell[6], hscore?"%d":"--", hscore);
	}

	// [7] HITS
	sprintf( cell[7],"%d", srv->hits);

	// [8] RESP. media
	if (srv->ecmok)
		sprintf( cell[8],"%d ms", (int)(srv->ecmoktime/srv->ecmok) );
	else
		sprintf( cell[8],"-- ms");

	// [9] LAST CW ha
	if (srv->lastecmtime) {
		d = (ticks - srv->lastecmtime)/1000;
		if (d<60) sprintf( cell[9],"%us", d);
		else if (d<3600) sprintf( cell[9],"%um", d/60);
		else sprintf( cell[9],"%uh", d/3600);
	}
	else strcpy( cell[9], "--");

	// [10] QT CARDS + [11] CARDS (caid/pacote em laranja + idents) + [12] HOPS
	{
		struct cs_card_data *card = srv->card;
		int ncards = 0;
		while (card) { ncards++; card = card->next; }
		if (srv->connection.status>0) sprintf( cell[10], "%d", ncards );
		else strcpy( cell[10], "--");
		// v1.80.0 SERVER STANDBY: estado visivel na coluna dos cards
		if (srv->connection.status>0) {
			int npaused = noans_count(&srv->sb, ticks);
			if ( srv->sb.sleeping && ((int32_t)(ticks - srv->sb.until) < 0) )
				sprintf( cell[11], "<div style='font-size:12px;'><span class='caidorange'>Standby %ds</span> (no ecm answer)</div>", (int)((srv->sb.until - ticks)/1000)+1 );
			if (npaused)
				sprintf( cell[11]+strlen(cell[11]), "<div class='muted' style='font-size:11px;'>%d channel%s paused on this reader</div>", npaused, npaused>1?"s":"" );
		}
		card = srv->card;
		while (card) {
			char line[2300] = "";
			char *pkg = caid_pkg_name(card->caid);
			sprintf( line, "<div style='border-top:1px solid var(--pline);padding-top:3px;margin-top:3px;font-size:12px;'><span class='caidorange'>%04x [%s]</span></div>", card->caid, pkg?pkg:"");
			if ( (strlen(cell[11])+strlen(line)) < (sizeof(cell[11])-48) ) strcat( cell[11], line );
			int pi;
			for (pi=0; pi<card->nbprov; pi++) {
				char iline[512];
				char *pn = providerID(card->caid, card->prov[pi]);
				snprintf( iline, sizeof(iline), "<div class='cardident'>%06x - %s</div>", card->prov[pi], pn?pn:"");
				if ( (strlen(cell[11])+strlen(iline)) < (sizeof(cell[11])-48) ) strcat( cell[11], iline );
			}
			char hline[256];
#ifdef CCCAM_CLI
			if (srv->type==TYPE_CCCAM)
				snprintf( hline, sizeof(hline), "<div style='padding-top:3px;margin-top:3px;'><span class='badge-blue'>hop %d</span></div>", card->uphops);
			else
#endif
				snprintf( hline, sizeof(hline), "<div style='padding-top:3px;margin-top:3px;' class='muted'>--</div>");
			if ( (strlen(cell[12])+strlen(hline)) < (sizeof(cell[12])-48) ) strcat( cell[12], hline );
			card = card->next;
		}
		if (srv->connection.status<=0) {
			if (srv->statmsg) {
				if (srv->connection.lastseen) {
					d = (ticks-srv->connection.lastseen)/1000;
					sprintf( cell[11],"%s<br><span class='muted' style='font-size:11px'>seen %dd %02dh</span>", srv->statmsg, d/86400, (d/3600)%24);
				}
				else strcpy( cell[11], srv->statmsg);
			}
			else strcpy( cell[11], " ");
		}
	}

	// [15] TRUTH (v1.62): % de CWs validas + raw/wrap + nodeid do cartao
	{
		int tt = srv->ecmok + srv->cwbad;
		int pct = tt ? (srv->ecmok*100)/tt : 0;
		const char *cls = pct>=90?"g":(pct>=60?"a":"r");
		char extra[256] = "";
		if (srv->cws_raw || srv->cws_wrap)
			snprintf( extra, sizeof(extra), "<br><span class='muted' style='font-size:10px'>RAW %u / WRAP %u</span>", srv->cws_raw, srv->cws_wrap);
		// v1.63 SHEEP: divergencia da maioria (a ovelha limpa)
		if (srv->sheep_served >= 5) {
			int dvs = (srv->sheep_diverged*100)/srv->sheep_served;
			snprintf( extra+strlen(extra), sizeof(extra)-strlen(extra),
				"<br><span class='%s' style='font-size:10px'>SHEEP %d/%d (%d%%)%s</span>",
				dvs>=80?"caidgreen":"muted", srv->sheep_diverged, srv->sheep_served, dvs,
				dvs>=80?" *":"" );
		}
		if (srv->nodeid[0])
			snprintf( extra+strlen(extra), sizeof(extra)-strlen(extra), "<br><span class='muted' style='font-size:10px;font-family:monospace'>%02x%02x%02x%02x%02x%02x%02x%02x</span>",
				srv->nodeid[0],srv->nodeid[1],srv->nodeid[2],srv->nodeid[3],srv->nodeid[4],srv->nodeid[5],srv->nodeid[6],srv->nodeid[7]);
		sprintf( cell[15], "<span class='dot %s'></span> %d%%%s", cls, pct, extra);
	}

	// [11] ACTIONS
	strcpy( cell[13], "<span style='display:inline-flex;gap:2px;white-space:nowrap;'>");
	if ( !(srv->flags&(FLAG_DELETE|FLAG_EXPIRED)) ) {
		if (srv->flags&FLAG_DISABLE) {
			sprintf( temp," <span class='icobtn on' title='Enable' onclick=\"imgrequest('/server?id=%d&action=enable',this);setTimeout('updateDiv()',600)\">ON</span>",srv->id);
			strcat( cell[13], temp );
		}
		else {
			sprintf( temp," <span class='icobtn off' title='Disable' onclick=\"imgrequest('/server?id=%d&action=disable',this);setTimeout('updateDiv()',600)\">OFF</span>",srv->id);
			strcat( cell[13], temp );
		}
	}
	sprintf( temp," <span class='icobtn inf' title='Info completa do server (todos os cards e detalhes)' onclick=\"location.href='/server?id=%d'\">INF</span>",srv->id);
	strcat( cell[13], temp );
	sprintf( temp," <span class='icobtn ed' title='Edit line (popup: protocol, host, user, pass, options)' onclick=\"leOpen('server',%d)\">Edit</span>",srv->id);
	strcat( cell[13], temp );
	sprintf( temp," <span class='icobtn del' title='Delete this entry from Servers.cfg' onclick=\"if(confirm('Delete server %s:%d from the config file?')) imgrequest('/server?id=%d&action=delete',this);setTimeout('updateDiv()',900)\">DEL</span>",srv->host?srv->host->name:"?",srv->port,srv->id);
	strcat( cell[13], temp );
	strcat( cell[13], "</span>");
}

void alltotal_servers( int *all, int *cccam, int *newcamd )
{
	*all = 0;
	*cccam = 0;
	*newcamd = 0;

	struct server_data *srv=cfg.server;
	while (srv) {
		(*all)++;
		if (srv->type==TYPE_CCCAM) (*cccam)++;
		else if (srv->type==TYPE_NEWCAMD) (*newcamd)++;
		srv=srv->next;
	}
}

void allconnected_servers( int *all, int *cccam, int *newcamd )
{
	*all = 0;
	*cccam = 0;
	*newcamd = 0;

	struct server_data *srv=cfg.server;
	while (srv) {
		if ( !IS_DISABLED(srv->flags)&&(srv->handle>0) ) {
			(*all)++;
			if (srv->type==TYPE_CCCAM) (*cccam)++;
			else if (srv->type==TYPE_NEWCAMD) (*newcamd)++;
		}
		srv=srv->next;
	}
}

// v1.70.27 CHANHEALTH: pagina de observabilidade por canal (/chanhealth) - v1.70.28 integrada no menu/tema
void http_send_chanhealth(int sock, http_request *req)
{
	struct tcp_buffer_data tcpbuf;
	char line[640];
	int i;
	tcp_init(&tcpbuf);
	tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok));
	tcp_write(&tcpbuf, sock, http_html, strlen(http_html));
	tcp_write(&tcpbuf, sock, http_head, strlen(http_head));
	tcp_write(&tcpbuf, sock, http_link, strlen(http_link));
	tcp_writestr(&tcpbuf, sock, "<title>Channel Health</title>\n<meta http-equiv='refresh' content='15'>");
	tcp_writestr(&tcpbuf, sock, "<style>");
	tcp_write(&tcpbuf, sock, style_css, strlen(style_css));
	tcp_writestr(&tcpbuf, sock, "</style>");
	tcp_write(&tcpbuf, sock, http_head_, strlen(http_head_));
	tcp_writestr(&tcpbuf, sock, "<body>");
	tcp_write_menu(&tcpbuf, sock, PAGE_CHANHEALTH);
	tcp_writestr(&tcpbuf, sock, "<div id='mainDiv' style='padding:16px'>");
	snprintf(line, sizeof(line),
		"<h2>Channel Health</h2><p>Saude por canal e auto-deteccao de porta envenenada (CAIDGUARD=<b>%s</b>). "
		"<b>NOK</b> = re-pedido do cliente (a CW nao serviu). <b>envenenado</b> = NOK alto + outro CAID no mesmo SID saudavel. "
		"<b>lento</b> = latencia media alta (fonte lenta).</p>",
		(g_caidguard==2)?"ENFORCE":(g_caidguard==1)?"LOG":"OFF");
	tcp_writestr(&tcpbuf, sock, line);
	tcp_writestr(&tcpbuf, sock,
		"<table class='infotable'><thead><tr><th>Canal</th><th>CWs</th><th>NOK</th><th>NOK%</th>"
		"<th>Lat media (ms)</th><th>Lat max (ms)</th><th>Estado</th></tr></thead><tbody>");
	for (i=0; i<CHANHEALTH_MAX; i++) {
		struct chanhealth_data *e = &g_chanhealth[i];
		if (!e->caid || !e->cwcount) continue;
		uint32_t nokpct = (e->nokcount*100)/e->cwcount;
		uint32_t latavg = e->lat_sum/e->cwcount;
		const char *st="ok"; const char *col="#5EEAD4";
		if (chanhealth_is_poisoned(e->caid, e->sid)) { st="envenenado"; col="#f66"; }
		else if (latavg>1000) { st="lento"; col="#fc6"; }
		snprintf(line, sizeof(line),
			"<tr><td>%s <span style='color:#888'>(%04x:%04x)</span></td><td>%u</td><td>%u</td><td>%u%%</td>"
			"<td>%u</td><td>%u</td><td style='color:%s;font-weight:bold'>%s</td></tr>",
			getchname(e->caid, 0, e->sid), e->caid, e->sid, e->cwcount, e->nokcount, nokpct, latavg, e->lat_max, col, st);
		tcp_writestr(&tcpbuf, sock, line);
	}
	tcp_writestr(&tcpbuf, sock, "</tbody></table></div></body></html>");
	tcp_flush(&tcpbuf, sock);
}

void http_send_servers(int sock, http_request *req)
{
	char http_buf[5000];
	char rowbuf[18000];
	struct tcp_buffer_data tcpbuf;

	char cell[16][2048];
	struct server_data *srv;
	int i;

	// Action
	char *str_action = isset_get( req, "action");
	int get_action = 0;
	if (str_action) {
		if (!strcmp(str_action,"div")) get_action = 1;
		else if (!strcmp(str_action,"row")) get_action = 2;
		else str_action = NULL;
	}
	if (!str_action) str_action = "page";
	//
	char *str_type = isset_get( req, "type");
	int get_type = 0;
	if (str_type) {
		if (!strcmp(str_type,"cccam"))  get_type = 1;
		else if (!strcmp(str_type,"newcamd")) get_type = 2;
		else str_type = NULL;
	}
	if (!str_type) str_type = "all";
	//
	char *str_list = isset_get( req, "list");
	int get_list = LIST_ALL;
	if (str_list) {
		if (!strcmp(str_list,"connected")) get_list = LIST_CONNECTED;
		else if (!strcmp(str_list,"disconnected")) get_list = LIST_DISCONNECTED;
		else str_list = NULL;
	}
	if (!str_list) str_list = "all";

	//
	char *id = isset_get( req, "id");
	// Get Server ID
	if (id)	{
		i = atoi(id);
		//look for server
		srv = cfg.server;
		while (srv) {
			if (!(srv->flags&FLAG_DELETE)) {
				if (srv->id==(uint32_t)i) break;
			}
			srv = srv->next;
		}
		if (!srv) return;
		char *action = isset_get( req, "action");
		if (action) {
			if (!strcmp(action,"disable")) {
				srv->flags |= FLAG_DISABLE;
				if (srv->connection.status>0) disconnect_srv(srv);
			}
			else if (!strcmp(action,"enable")) {
				srv->flags &= ~FLAG_DISABLE;
				srv->host->checkiptime = 0;
			}
		}			
		// Send XML CELLS (v1.62: 16 celulas)
		getservercells(srv,cell);
		for(i=0; i<16; i++) xmlescape( cell[i] );
		char buf[32000] = "";
		snprintf( buf, sizeof(buf), "<server>\n<c0>%s</c0>\n<c1>%s</c1>\n<c2>%s</c2>\n<c3>%s</c3>\n<c4>%s</c4>\n<c5>%s</c5>\n<c6>%s</c6>\n<c7>%s</c7>\n<c8>%s</c8>\n<c9>%s</c9>\n<c10>%s</c10>\n<c11>%s</c11>\n<c12>%s</c12>\n<c13>%s</c13>\n<c14>%s</c14>\n<c15>%s</c15>\n</server>\n",cell[0],cell[1],cell[2],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11],cell[12],cell[13],cell[14],cell[15] );
		http_send_xml( sock, req, buf, strlen(buf));
		return;
	}

	tcp_init(&tcpbuf);
	tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok) );
	if (get_action==0) {
		tcp_write(&tcpbuf, sock, http_html, strlen(http_html) );
		tcp_write(&tcpbuf, sock, http_head, strlen(http_head) );
		sprintf( http_buf, html_title, cfg.http.title, "Servers"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_write(&tcpbuf, sock, http_link, strlen(http_link) );
		tcp_write(&tcpbuf, sock, http_style, strlen(http_style) );
		// JS
		tcp_write(&tcpbuf, sock, http_javascript, strlen(http_javascript) );
        tcp_writestr(&tcpbuf, sock, "\n<script type='text/javascript'>");
		// ACTIONS REQUEST
		tcp_writestr(&tcpbuf, sock, "\nfunction imgrequest( url, el )\n{\n	var httpRequest;\n	try { httpRequest = new XMLHttpRequest(); }\n	catch (trymicrosoft) { try { httpRequest = new ActiveXObject('Msxml2.XMLHTTP'); } catch (oldermicrosoft) { try { httpRequest = new ActiveXObject('Microsoft.XMLHTTP'); } catch(failed) { httpRequest = false; } } }\n	if (!httpRequest) { alert('Your browser does not support Ajax.'); return false; }\n	if ( typeof(el)!='undefined' ) {\n		el.onclick = null;\n		el.style.opacity = '0.7';\n		httpRequest.onreadystatechange = function()\n		{\n			if (httpRequest.readyState == 4) if (httpRequest.status == 200) el.style.opacity = '0.3';\n		}\n	}\n	httpRequest.open('GET', url, true);\n	httpRequest.send(null);\n}\n");
		// UPD ROW
		tcp_writestr(&tcpbuf, sock, "\nfunction xmlupdateRow( xmlDoc, id )\n{\n	var row = document.getElementById(id);\n	if (!row) return;\n	var last = row.cells.item(row.cells.length-1);\n	if (last && last.matches && last.matches(':hover')) return;\n	for (var ci=0; ci<13; ci++) {\n		var el = xmlDoc.getElementsByTagName('c'+ci)[0];\n		if (el && el.childNodes[0]) row.cells.item(ci).innerHTML = el.childNodes[0].nodeValue;\n	}\n	var el15 = xmlDoc.getElementsByTagName('c15')[0];\n	if (el15 && el15.childNodes[0] && row.cells.length>13) row.cells.item(13).innerHTML = el15.childNodes[0].nodeValue;\n	var el13 = xmlDoc.getElementsByTagName('c13')[0];\n	if (el13 && el13.childNodes[0] && row.cells.length>14) row.cells.item(14).innerHTML = el13.childNodes[0].nodeValue;\n	var stel = xmlDoc.getElementsByTagName('c14')[0];\n	if (stel && stel.childNodes[0]) { row.className = row.className.replace(/ row-(online|offline|busy)/,'') + ' row-' + stel.childNodes[0].nodeValue; }\n}\n" );
		char url[256];
		sprintf( url, "'/servers?id='+idx");
		sprintf( http_buf, HTTP_UPDATE_ROW, url);
/////"\nvar idx = 0;\nvar lastidx = 0;\nvar requestError = 0;\nfunction updateRow()\n{\n	if (lastidx!=idx) {\n		requestError = 0;\n		lastidx = idx;\n	}\n	if ( !requestError && (idx>0) ) {\n		var httpRequest;\n		try {\n			httpRequest = new XMLHttpRequest();  // Mozilla, Safari, etc\n		}\n		catch(trymicrosoft) {\n			try {\n				httpRequest = new ActiveXObject('Msxml2.XMLHTTP');\n			}\n			catch(oldermicrosoft) {\n				try {\n					httpRequest = new ActiveXObject('Microsoft.XMLHTTP');\n				}\n				catch(failed) {\n					httpRequest = false;\n				}\n			}\n		}\n		if (!httpRequest) {\n			alert('Your browser does not support Ajax.');\n			return false;\n		}\n		var savedidx = idx;\n		// Action http_request\n		httpRequest.onreadystatechange = function()\n		{\n			if (httpRequest.readyState == 4) {\n				if (httpRequest.status == 200) {\n					requestError=0;\n					xmlupdateRow( httpRequest.responseXML, 'Row'+savedidx );\n				}\n				else {\n					requestError++;\n				}\n				t = setTimeout('updateRow()',1000);\n			}\n		}\n		httpRequest.open('GET', %s, true);\n		httpRequest.send(null);\n		requestError++;\n	} else t = setTimeout('updateRow()',1000);\n}\n"
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		// UPD DIV
		sprintf( url, "/servers?action=div&type=%s&list=%s", str_type, str_list);
		sprintf( http_buf, HTTP_UPDATE_DIV, cfg.http.autorefresh*1000, url);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		//
		tcp_writestr(&tcpbuf, sock, "\nfunction start()\n{\n	setautorefresh(autorefresh);\n}");
		tcp_writestr(&tcpbuf, sock, "\n</script>\n");
		tcp_write(&tcpbuf, sock, http_head_, strlen(http_head_) );
		tcp_writestr(&tcpbuf, sock, "<body onload=\"start();\">");
		tcp_write_menu(&tcpbuf, sock,PAGE_SERVERS);
		// DIV
		tcp_writestr(&tcpbuf, sock, "<div id='mainDiv'>");
	}
	//
	int iall, icccam, inewcamd; // Total
	alltotal_servers( &iall, &icccam, &inewcamd );
	int jall, jcccam, jnewcamd; // Connected
	allconnected_servers( &jall, &jcccam, &jnewcamd );
	//
	int connected = jall;
	int total = iall;
	if (get_type==1) { connected=jcccam; total=icccam; }
	else if (get_type==2) { connected=jnewcamd; total=inewcamd; }
	//
	tcp_writestr(&tcpbuf, sock, "<select style=\"width:200px;\" onchange=\"parent.location.href='/servers?type='+this.value\">");
	sprintf( http_buf, "<option value=all>All Servers (%d/%d)</option>",jall, iall );
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	if (inewcamd) {
		if (get_type==2) sprintf( http_buf, "<option value=newcamd selected>Newcamd Servers (%d/%d)</option>",jnewcamd,inewcamd );
		else sprintf( http_buf, "<option value=newcamd>Newcamd Servers (%d/%d)</option>",jnewcamd,inewcamd );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
	if (icccam) {
		if (get_type==1) sprintf( http_buf, "<option value=cccam selected>CCcam Servers (%d/%d)</option>",jcccam,icccam );
		else sprintf( http_buf, "<option value=cccam>CCcam Servers (%d/%d)</option>",jcccam,icccam );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
	tcp_writestr(&tcpbuf, sock, "</select>");
	//
	char *class1 = "button"; char *class2 = "sbutton";
	char *class;
	if (get_list==LIST_ALL) class = class2; else class = class1;
	sprintf( http_buf," <input type=button class=%s onclick=\"parent.location='/servers?type=%s&amp;list=all'\" value='All (%d)'>",class,str_type,total);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	if (get_list==LIST_CONNECTED) class = class2; else class = class1;
	sprintf( http_buf," <input type=button class=%s onclick=\"parent.location='/servers?type=%s&amp;list=connected'\" value='Connected (%d)'>",class,str_type,connected);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	if (get_list==LIST_DISCONNECTED) class = class2; else class = class1;
	sprintf( http_buf," <input type=button class=%s onclick=\"parent.location='/servers?type=%s&amp;list=disconnected'\" value='Disconnected (%d)'>",class,str_type,total-connected);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	// Table
	sprintf( http_buf, "<br><div style='overflow-x:auto;max-width:100%%'><table class='maintable stickyhead' width=100%%>\n");
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	srv = cfg.server;
	int alt = 0;

	// v1.51: agrupamento por protocolo (cfg.server + cfg.cacheexserver), com o
	// cabecalho da tabela repetido em cada grupo
	struct {
		const char *title;
		int type;
	} groups[] = {
		{ "NEWCAMD", TYPE_NEWCAMD },
		{ "CCCAM", TYPE_CCCAM },
		{ "MGCAMD", TYPE_MGCAMD },
		{ "CS378X", TYPE_CS378X },
		{ "CAMD35", TYPE_CAMD35 }
	};
	int ngroups = (int)(sizeof(groups)/sizeof(groups[0]));

	int g;
	for (g=0; g<ngroups; g++) {
		int wanttype = groups[g].type;
		if ( (get_type==1 && wanttype!=TYPE_CCCAM) || (get_type==2 && wanttype!=TYPE_NEWCAMD) ) continue;
		// ha servers deste tipo (nas duas listas, aplicando o filtro)?
		int found = 0;
		srv = cfg.server;
		while (srv) {
			if (!(srv->flags&FLAG_DELETE) && (srv->guigroup?srv->guigroup:srv->type)==wanttype)
			if ( ((get_list&LIST_CONNECTED)&&(srv->handle>0))||((get_list&LIST_DISCONNECTED)&&(srv->handle<=0))||(get_list==LIST_ALL) ) { found = 1; break; }
			srv = srv->next;
		}
		if (!found) {
			srv = cfg.cacheexserver;
			while (srv) {
				if (!(srv->flags&FLAG_DELETE) && (srv->guigroup?srv->guigroup:srv->type)==wanttype)
				if ( ((get_list&LIST_CONNECTED)&&(srv->handle>0))||((get_list&LIST_DISCONNECTED)&&(srv->handle<=0))||(get_list==LIST_ALL) ) { found = 1; break; }
				srv = srv->next;
			}
		}
		if (!found) continue;
		// separador do protocolo + cabecalho
		sprintf( http_buf, "<tr class='proto-sep'><td colspan=15><b>%s</b> <span class='muted'>servers</span></td></tr>\n", groups[g].title);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_writestr(&tcpbuf, sock, "<tr class='proto-head'><th>Reader</th><th>IP</th><th>Port</th><th>Time</th><th>ECM OK</th><th>Total %</th><th>Health</th><th>Hits</th><th>Resp.</th><th>Last Cw</th><th>Qt. Cards</th><th>Cards</th><th style='width:80px;min-width:80px;'>Hop's</th><th>Truth</th><th style='width:110px;min-width:110px;'>Actions</th></tr>\n");
		// as linhas deste protocolo (lista normal + lista cacheex)
		int listi;
		for (listi=0; listi<2; listi++) {
			srv = listi ? cfg.cacheexserver : cfg.server;
			while (srv) {
				if (!(srv->flags&FLAG_DELETE))
				if ((srv->guigroup?srv->guigroup:srv->type)==wanttype)
				if ( ((get_list&LIST_CONNECTED)&&(srv->handle>0))||((get_list&LIST_DISCONNECTED)&&(srv->handle<=0))||(get_list==LIST_ALL) ) {
					if (alt==1) alt=2; else alt=1;
					getservercells(srv,cell);
					snprintf( rowbuf, sizeof(rowbuf),"<tr id=\"Row%d\" class=\"alt%d row-%s\" onMouseOver='setupdateRow(%d)' onMouseOut='setupdateRow(0)'><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td></tr>\n",srv->id,alt,cell[14],srv->id,cell[0],cell[1],cell[2],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11],cell[12],cell[15],cell[13]);
					tcp_write(&tcpbuf, sock, rowbuf, strlen(rowbuf) );
				}
				srv = srv->next;
			}
		}
	}

	// ===== ECM DEDUP (1 pedido unico por ECM em voo) =====
	// renderizado no page E no div (autorefresh AJAX) para nao desaparecer
	if ( (get_action==0)||(get_action==ACTION_DIV) ) {
		tcp_writestr(&tcpbuf, sock, "<div class=stat-section style='margin:10px 0'><h3 class=stitle >ECM dedup (all readers)</h3><div class=stat-value>");
		if ((g_ecm_unique+g_ecm_dedup)>0) {
			sprintf( http_buf, "Unique requests to the reader: <b>%d</b> | Repeats avoided (dedup): <b>%d</b> (%d%%%%)<br>", g_ecm_unique, g_ecm_dedup, (g_ecm_unique+g_ecm_dedup)?((g_ecm_dedup*100)/(g_ecm_unique+g_ecm_dedup)):0);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		}
		else tcp_writestr(&tcpbuf, sock, "No ECM activity yet.<br>");
		// top de canais com mais dedup
		uint16_t dcaid[8]; uint16_t dsid[8]; uint32_t duni[8]; uint32_t dded[8];
		int dn = dedup_ch_top(8, dcaid, dsid, duni, dded);
		if (dn>0) {
			tcp_writestr(&tcpbuf, sock, "<table class=maintable style='margin-top:6px'><tr><th>Channel</th><th>CAID</th><th>SID</th><th>Unique</th><th>Avoided</th></tr>");
			int di;
			for (di=0; di<dn; di++) {
				char *chname = NULL;
				struct chninfo_data *chn = cfg.chninfo;
				while (chn) {
					if ( (chn->caid==dcaid[di]) && (chn->sid==dsid[di]) ) { chname = chn->name; break; }
					chn = chn->next;
				}
				sprintf( http_buf, "<tr><td>%s</td><td>%04X</td><td>%04X</td><td>%u</td><td><b>%u</b></td></tr>", chname?chname:"-", dcaid[di], dsid[di], duni[di], dded[di]);
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
			tcp_writestr(&tcpbuf, sock, "</table>");
		}
		tcp_writestr(&tcpbuf, sock, "</div></div>");
	}

	if (get_action==0) {
		tcp_writestr(&tcpbuf, sock, "</div></body></html>");
	}
	tcp_flush(&tcpbuf, sock);
}



void http_send_server(int sock, http_request *req)
{
	char http_buf[2048];
	struct tcp_buffer_data tcpbuf;
	char *provname;
	char *pkgname;

	//
	int get_id;
	char *str_id = isset_get( req, "id");
	if (str_id)	get_id = atoi(str_id); else return;

	//look for server
	struct server_data *srv = getsrvbyid( get_id );
	if (!srv) {
		tcp_init(&tcpbuf);
		tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok) );
		sprintf( http_buf, "<br>Server not found (id=%d)<br>", get_id);
		tcp_flush(&tcpbuf, sock);
		return;
	}
	//
	// Action
	char *str_action = isset_get( req, "action");
	int get_action = 0;
	if (str_action) {
		if (!strcmp(str_action,"div")) get_action = 1;
		else if (!strcmp(str_action,"row")) get_action = 2;
		else if (!strcmp(str_action,"disable")) get_action = 3;
		else if (!strcmp(str_action,"enable")) get_action = 4;
		else if (!strcmp(str_action,"status")) get_action = 5;
		else if (!strcmp(str_action,"info")) get_action = 6; // XML info
		else if (!strcmp(str_action,"debug")) get_action = 7;
		else if (!strcmp(str_action,"dbginfo")) get_action = 8;
		else if (!strcmp(str_action,"delete")) get_action = 9; // v1.51: DELETE persistente
		else str_action = NULL;
	}
	if (!str_action) str_action = "page";
	//
	if (get_action==8) {
		char dbg[1024];
		sprintf( dbg, "<div class='dbginfo'><b>%s:%d</b> | Type: %s | Status: %s | Busy: %s<br>ECM: %d requests, %d OK (%d%%) | Hits: %d | %s</div>",
			srv->host? (char*)srv->host->name : "?", srv->port,
			(srv->type==TYPE_NEWCAMD)?"Newcamd":(srv->type==TYPE_CCCAM)?"CCcam":"Unknown",
			srv->connection.status>0?"CONNECTED":(srv->connection.status<0?"CONNECTING...":"OFFLINE"),
			srv->busy?"yes":"no",
			srv->ecmnb, srv->ecmok, srv->ecmnb?(srv->ecmok*100)/srv->ecmnb:0, srv->hits,
			srv->statmsg?srv->statmsg:"");
		http_send_text(sock, dbg);
		return;
	}
	if (get_action==3) {
		srv->flags |= FLAG_DISABLE;
		if (srv->connection.status>0) disconnect_srv(srv);
		// v1.51: persistente - comenta a linha no Servers.cfg
		{
			char match[160];
			snprintf( match, sizeof(match), "%s %d", srv->host? (char*)srv->host->name : "", srv->port); // seguranca: nunca excede match[160]
			config_line_edit("Servers.cfg", match, 0);
		}
		http_send_ok(sock);
		return;
	}
	else if (get_action==4) {
		srv->flags &= ~FLAG_DISABLE;
		srv->host->checkiptime = 0;
		// v1.51: persistente - descomenta a linha no Servers.cfg
		{
			char match[160];
			snprintf( match, sizeof(match), "%s %d", srv->host? (char*)srv->host->name : "", srv->port); // seguranca: nunca excede match[160]
			config_line_edit("Servers.cfg", match, 1);
		}
		http_send_ok(sock);
		return;
	}
	else if (get_action==9) {
		// v1.51: DELETE - remove a linha do Servers.cfg
		srv->flags |= (FLAG_DELETE|FLAG_DISABLE);
		if (srv->connection.status>0) disconnect_srv(srv);
		{
			char match[160];
			snprintf( match, sizeof(match), "%s %d", srv->host? (char*)srv->host->name : "", srv->port); // seguranca: nunca excede match[160]
			config_line_edit("Servers.cfg", match, 2);
		}
		http_send_ok(sock);
		return;
	}
	else if (get_action==5) {
		if (srv->handle>0) http_send_text(sock,"connected"); else http_send_text(sock,"disconnected");
		tcp_flush(&tcpbuf, sock);
		return;
	}
	else if (get_action==7) {
		flagdebug = getdbgflag( DBG_SERVER, 0, srv->id);
		http_send_ok(sock);
		return;
	}
	//

	// Send Server infoPage
	tcp_init(&tcpbuf);
	tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok) );
	tcp_write(&tcpbuf, sock, http_html, strlen(http_html) );
	tcp_write(&tcpbuf, sock, http_head, strlen(http_head) );
	sprintf( http_buf, html_title, cfg.http.title, "Server"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	tcp_write(&tcpbuf, sock, http_link, strlen(http_link) );
	tcp_write(&tcpbuf, sock, http_style, strlen(http_style) );
	tcp_write(&tcpbuf, sock, http_javascript, strlen(http_javascript) );
	tcp_write(&tcpbuf, sock, http_head_, strlen(http_head_) );
	tcp_write(&tcpbuf, sock, http_body, strlen(http_body) );
	tcp_write_menu(&tcpbuf, sock,0);

	tcp_writestr(&tcpbuf, sock, "<table width=100%><tr><td style=\"vertical-align:top; width:40%\">");
	//
	tcp_writestr(&tcpbuf, sock, "<table class=infotable><tbody>\n<tr><th colspan=2>Server Informations</th></tr>\n" );
	// Host:Port
	snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Host</td><td class=right>%s : %d</td></tr>\n", srv->host->name, srv->port);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	// Server Type
	tcp_writestr(&tcpbuf, sock, "<tr><td class=left>Type</td><td class=right>");
	if (srv->type==TYPE_CCCAM) tcp_writestr(&tcpbuf, sock, "CCcam</td></tr>\n");
	else if (srv->type==TYPE_NEWCAMD) tcp_writestr(&tcpbuf, sock, "Newcamd</td></tr>\n");
	// USER
	snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>User</td><td class=right>%s</td></tr>\n",srv->user );
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	// Connection Time
	if (srv->connection.status>0) {
		tcp_writestr(&tcpbuf, sock, "<tr><td class=left>Status</td><td class=right>Connected</td></tr>\n");
		uint32_t d = (GetTickCount()-srv->connection.time)/1000;
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Connection time</td><td class=right>%02dd %02d:%02d:%02d</td></tr>\n", d/(3600*24), (d/3600)%24, (d/60)%60, d%60);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		// IP
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>IP Address</td><td class=right>%s</td></tr>\n",(char*)ip2string(srv->host->ip) );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		if (srv->type==TYPE_CCCAM) {
			// Version
			snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Version</td><td class=right>%s</td></tr>\n", srv->version);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			// Nodeid
			snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>NodeID</td><td class=right>%02x%02x%02x%02x%02x%02x%02x%02x</td></tr>\n", srv->nodeid[0],srv->nodeid[1],srv->nodeid[2],srv->nodeid[3],srv->nodeid[4],srv->nodeid[5],srv->nodeid[6],srv->nodeid[7]);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		}
	}
	else {
		tcp_writestr(&tcpbuf, sock, "<tr><td class=left>Status</td><td class=right>Disconnected</td></tr>\n");
		if (srv->connection.lastseen) {
			uint32_t d = (GetTickCount()-srv->connection.lastseen)/1000;
			snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Last Seen</td><td class=right>%02dd %02d:%02d:%02d</td></tr>\n", d/(3600*24),(d/3600)%24,(d/60)%60,d%60);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		}
	}
	// UPTIME
	if ( srv->connection.uptime || (srv->connection.status>0) ) {
		uint32_t uptime;
		if (srv->connection.status>0) uptime = (GetTickCount()-srv->connection.time)+srv->connection.uptime; else uptime = srv->connection.uptime;
		uptime /= 1000;
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Uptime</td><td class=right>%02dd %02d:%02d:%02d</td></tr>",uptime/(3600*24),(uptime/3600)%24,(uptime/60)%60,uptime%60);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
	// Priority
	snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Priority</td><td class=right>%d</td></tr>", srv->priority);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	// EOT
	tcp_writestr(&tcpbuf, sock, "</tbody></table><br>\n" );
	if (srv->ecmnb) {
		// Ecm Stat
		tcp_writestr(&tcpbuf, sock, "<table class=\"infotable\"><tbody>\n" );
		tcp_writestr(&tcpbuf, sock, "<tr><th colspan=2>ECM Statistics</th></tr>\n" );
		sprintf( http_buf, "<tr><td class=left>Total ECM requests</td><td class=right>%d</td></tr>\n", srv->ecmnb);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		sprintf( http_buf, "<tr><td class=left>Good ECM answer</td><td class=right>%d</td></tr>\n", srv->ecmok);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		//Ecm Time
		if (srv->ecmok) {
			snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Average Time</td><td class=right>%d ms</td></tr>\n", srv->ecmok?((srv->ecmoktime/srv->ecmok)):0 );
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		}
		// EOT
		tcp_writestr(&tcpbuf, sock, "</tbody></table><br>\n" );
	}

	tcp_writestr(&tcpbuf, sock, "</td><td style=\"vertical-align:top;\">");

	if (srv->cstat[0].csid) { //Print used profiles
		sprintf( http_buf, "<br>Used Profiles<br><table class=option><tr><th width=200px>Profile name</th><th width=90px>Total ECM</th><th width=90px>Ecm OK</th><th width=90px>Ecm Time</th></tr>");
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		int alt=0;
		int i;
		for ( i=0; i<MAX_CSPORTS; i++ ) {
			if (!srv->cstat[i].csid) break;
			struct cardserver_data *cs = getcsbyid(srv->cstat[i].csid);
			if (!cs) continue;
			if (alt==1) alt=2; else alt=1;
			//Profile name
			snprintf( http_buf, sizeof(http_buf),"<tr><td class=alt%d><a href=\"/profile?id=%d\">%s</a></td>",alt, cs->id, cs->name); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			//TotalECM
			sprintf( http_buf, "<td class=alt%d align=center>%d</td>",alt, srv->cstat[i].ecmnb ); //,cs->ecmdenied);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			//ECM OK
			tcp_writeecmdata(&tcpbuf, sock, srv->cstat[i].ecmok, srv->cstat[i].ecmnb );
			//ECM TIME
			int temp;
			if (srv->cstat[i].ecmok) temp =  srv->cstat[i].ecmoktime/srv->cstat[i].ecmok; else temp=0;
			if (temp)
				sprintf( http_buf, "<td class=alt%d align=center>%dms</td>",alt, temp);
			else
				sprintf( http_buf, "<td class=alt%d align=center>-- ms</td>",alt);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			//Close Row
			sprintf( http_buf,"</tr>");
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		}
		sprintf( http_buf,"</table>");
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
	// EOT
	tcp_writestr(&tcpbuf, sock, "</td></tr></table>");


		if (srv->handle>0) {
			// Print CardList
			if (srv->type==TYPE_CCCAM) {
				sprintf( http_buf, "<br>Total Cards = %d ( Hop1 = %d, Hop2 = %d )<br><table class=maintable width=100%%><tr><th width=120px>NodeID_CardID</th><th width=150px>EcmOK</th><th width=70px>EcmTime</th><th>Caid/Providers</th></tr>",srv_cardcount(srv,-1), srv_cardcount(srv,1), srv_cardcount(srv,2));
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				struct cs_card_data *card = srv->card;
				int alt=0;
				while(card) {
					if (alt==1) alt=2; else alt=1;
#ifdef CCCAM_CLI
					snprintf( http_buf, sizeof(http_buf),"<tr><td class=alt%d>%02x%02x%02x%02x%02x%02x%02x%02x_%x</td>",alt, card->nodeid[0], card->nodeid[1], card->nodeid[2], card->nodeid[3], card->nodeid[4], card->nodeid[5], card->nodeid[6], card->nodeid[7], card->shareid);
#else
					snprintf( http_buf, sizeof(http_buf),"<tr><td class=alt%d>%x</td>",alt, card->id);
#endif
					tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

#ifdef CCCAM_CLI
					sprintf( http_buf,"<td class=alt%d>%d / %d<span style=\"float:right\">",alt,card->ecmok,card->ecmnb);
					tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

					if (card->ecmnb)					
						sprintf( http_buf,"%d%%</span></td>", card->ecmok*100/card->ecmnb);
					else
						sprintf( http_buf,"0%%</span></td>");
					tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

					if (card->ecmok)
						sprintf( http_buf,"<td class=alt%d align=center>%d ms</td>",alt, card->ecmoktime/card->ecmok );
					else
						sprintf( http_buf,"<td class=alt%d align=center>-- ms</td>",alt);
					tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

					{
						char cardbuf[4096] = "";
						card_groups_html( card, cardbuf, sizeof(cardbuf) );
						sprintf( http_buf,"<td class=alt%d>[%d]<div style='max-height:110px;overflow-y:auto;white-space:nowrap;'>%s</div>",alt,card->uphops,cardbuf);
						tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					}
#else
					{
						char cardbuf[4096] = "";
						card_groups_html( card, cardbuf, sizeof(cardbuf) );
						sprintf( http_buf,"<td class=alt%d><div style='max-height:110px;overflow-y:auto;white-space:nowrap;'>%s</div>",alt,cardbuf);
						tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					}
#endif
					sprintf( http_buf,"</td></tr>");
					tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

					card = card->next;
				}
				sprintf( http_buf,"</table>");
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
			else {
				sprintf( http_buf, "<br>Cards:<br><table class=maintable width=100%%><tr><th>Caid/Providers</th></tr>");
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

				struct cs_card_data *card = srv->card;
				int alt=0;
				while(card) {
					if (alt==1) alt=2; else alt=1;
					{
						char cardbuf[4096] = "";
						card_groups_html( card, cardbuf, sizeof(cardbuf) );
						sprintf( http_buf,"<td class=alt%d><div style='max-height:110px;overflow-y:auto;white-space:nowrap;'>%s</div>",alt,cardbuf);
						tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					}
					sprintf( http_buf,"</td></tr>");
					tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

					card = card->next;
				}
				sprintf( http_buf,"</table>");
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
		}

	tcp_flush(&tcpbuf, sock);
}


///////////////////////////////////////////////////////////////////////////////
// [CACHE]
///////////////////////////////////////////////////////////////////////////////

inline int isactivepeer(struct cachepeer_data *peer)
{
	if ( peer->ping>0 ) return 1;
	return 0;
}

void getcachecells(struct cachepeer_data *peer, char cell[14][2048] )
{
	char temp[2048];
	int i;
	for (i=0; i<14; i++) cell[i][0] = 0;
	// [0] CLIENT: host:port (+sms dot)
#ifdef NEWCACHE
	if ( (peer->protocol)&&(peer->ping>0) ) {
		if (peer->sms) {
			if (peer->sms->status==0) sprintf( cell[0],"<span style='float:right'><span class='smsdot new' title='New SMS'></span></span><a href='/cachepeer?id=%d'>%s:%d</a>", peer->id, peer->host->name,peer->port);
			else  sprintf( cell[0],"<span style='float:right'><span class='smsdot' title='SMS read'></span></span><a href='/cachepeer?id=%d'>%s:%d</a>", peer->id, peer->host->name,peer->port);
		}
		else sprintf( cell[0],"<a href='/cachepeer?id=%d'>%s:%d</a>", peer->id, peer->host->name,peer->port);
	}
	else
#endif
	sprintf( cell[0],"%s:%d", peer->host->name,peer->port);
	// [1] IP
	{
		char *p = getcountrycodebyip(peer->host->ip);
		if (p) sprintf( cell[1],"<img src='/flag_%s.gif' title='%s'> %s", p, getcountryname(p), (char*)ip2string(peer->host->ip) ); else sprintf( cell[1],"%s",(char*)ip2string(peer->host->ip) );
	}
	// [2] PROTOCOL
	if ( (peer->protocol)&&(peer->ping>0) ) {
		if (peer->ismultics) sprintf( cell[2],"Csp-Cache | Mcs1000 (*%d)", peer->protocol);
		else sprintf( cell[2],"Csp-Cache | Mcs1000 (%d)", peer->protocol);
	}
	else sprintf( cell[2],"Csp-Cache | Mcs1000");
	// [3] PING + [13] estado
	if (IS_DISABLED(peer->flags)) {
		strcpy( cell[13], "offline");
		sprintf( cell[3],"Dis.");
	}
	else {
		if ( peer->ping>0 ) {
			strcpy( cell[13], "online");
			sprintf( cell[3],"%d", peer->ping);
		}
		else {
			strcpy( cell[13], "offline");
			sprintf( cell[3],"?");
		}
	}
	// [4] REQUESTS / [5] REPLIES / [6] SENT REQ / [7] SENT REP
	sprintf( cell[4],"%d",peer->reqnb);
	sprintf( cell[5],"%d",peer->repok);
	sprintf( cell[6],"%d",peer->sentreq);
	sprintf( cell[7],"%d",peer->sentrep);
	// [8] CACHE HITS / [9] INSTANT HITS
	getstatcell( peer->hitnb, cfg.cache.hits, cell[8] );
	getstatcell( peer->ihitnb, peer->hitnb, cell[9] );
	// [10] LAST CHANNEL / [11] CAID:PROVID:SID
	if (peer->lastcaid) {
		sprintf( cell[10],"%s", getchname(peer->lastcaid, peer->lastprov, peer->lastsid) );
		sprintf( cell[11], "<span class='muted'>%04x:%06x:%04x</span>", peer->lastcaid, peer->lastprov, peer->lastsid );
	}
	else { strcpy( cell[10], " "); strcpy( cell[11], " "); }
	// [12] ACTIONS
	strcpy( cell[12], "<span style='display:inline-flex;gap:2px;white-space:nowrap;'>");
	if ( !(peer->flags&(FLAG_DELETE|FLAG_EXPIRED)) ) {
		if (peer->flags&FLAG_DISABLE) {
			sprintf( temp," <span class='icobtn on' title='Enable' onclick=\"imgrequest('/cachepeer?id=%d&action=enable',this);setTimeout('updateDiv()',600)\">ON</span>",peer->id);
			strcat( cell[12], temp );
		}
		else {
			sprintf( temp," <span class='icobtn off' title='Disable' onclick=\"imgrequest('/cachepeer?id=%d&action=disable',this);setTimeout('updateDiv()',600)\">OFF</span>",peer->id);
			strcat( cell[12], temp );
		}
	}
	sprintf( temp," <span class='icobtn del' title='Delete this entry from the config file' onclick=\"if(confirm('Delete peer %s:%d from the config file?')) imgrequest('/cachepeer?id=%d&action=delete',this);setTimeout('updateDiv()',900)\">DEL</span>",peer->host->name,peer->port,peer->id);
	strcat( cell[12], temp );
	// fix v1.70.13 (#56): popup de Edit tambem para Cache Peer (nao existia nenhum ate agora).
	sprintf( temp," <span class='icobtn ed' title='Edit line (popup)' onclick=\"leOpen('peer',%d)\">Edit</span>",peer->id);
	strcat( cell[12], temp );
	strcat( cell[12], "</span>");
}

struct cacheserver_data *getcacheserverbyid(uint32_t id)
{
	struct cacheserver_data *cache = cfg.cache.server;
	while (cache) {
		if (!(cache->flags&FLAG_DELETE))
			if (cache->id==id) return cache;
		cache = cache->next;
	}
	return NULL;
}


void http_send_cache(int sock, http_request *req)
{
	char http_buf[2048];
	struct tcp_buffer_data tcpbuf;
	struct cachepeer_data *peer;
	char cell[14][2048];

	char *peerid = isset_get( req, "peerid");
	// Get Peer ID
	if (peerid)	{
		int i = atoi(peerid);
		//look for server
		struct cacheserver_data *cache = cfg.cache.server;
		while (cache) {
			peer = cache->peer;
			while (peer) {
				if (peer->id==(uint32_t)i) break;
				peer = peer->next;
			}
			cache = cache->next;
		}
		if (!peer) return;
		// Send XML CELLS
		getcachecells(peer,cell);
		for(i=0; i<14; i++) xmlescape( cell[i] );
		char buf[9000] = "";
		snprintf( buf, sizeof(buf), "<peer>\n<c0>%s</c0>\n<c1>%s</c1>\n<c2>%s</c2>\n<c3>%s</c3>\n<c4>%s</c4>\n<c5>%s</c5>\n<c6>%s</c6>\n<c7>%s</c7>\n<c8>%s</c8>\n<c9>%s</c9>\n<c10>%s</c10>\n<c11>%s</c11>\n<c12>%s</c12>\n<c13>%s</c13>\n</peer>\n",cell[0],cell[1],cell[2],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11],cell[12],cell[13] );
		http_send_xml( sock, req, buf, strlen(buf));
		return;
	}

	// Param Action
	char *str_action = isset_get( req, "action");
	int get_action = 0;
	if (str_action) {
		if (!strcmp(str_action,"div")) get_action = 1;
		else if (!strcmp(str_action,"row")) get_action = 2;
		else if (!strcmp(str_action,"disable")) {
			str_action = NULL;
			char *str_z = isset_get( req, "z"); // server ID
			if (str_z) {
				int get_z = atoi(str_z);
				struct cacheserver_data *cache = cfg.cache.server;
				while (cache) {
					peer = cache->peer;
					while (peer) {
						if ( (peer->ping>0)&&(peer->hitnb<get_z) ) {
							peer->flags |= FLAG_DISABLE;
							peer->nbcards = 0;
							peer->ping = 0;
						}
						peer = peer->next;
					}
					cache = cache->next;
				}
			}
		}
		else if (!strcmp(str_action,"config")) {
			tcp_init(&tcpbuf);
			struct cacheserver_data *cache = cfg.cache.server;
			while (cache) {
				sprintf( http_buf, "\n\nCACHE PORT: %d\n", cache->port);
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				peer = cache->peer;
				while (peer) {
					if (peer->ping>0) {
						sprintf( http_buf, "CACHE PEER: %s %d\n", peer->host->name, peer->port);
						tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					}
					peer = peer->next;
				}
				cache = cache->next;
			}
			tcp_flush(&tcpbuf, sock);
			return;
		}
		else str_action = NULL;
	}
	if (!str_action) str_action = "page";
	//
	char *str_id = isset_get( req, "id"); // server ID
	int get_id = 0;
	if (str_id)	get_id = atoi(str_id);
	// Param List
	char *str_list = isset_get( req, "list");
	int get_list = LIST_ALL; // default: mostrar todos os peers
	if (str_list) {
		if (!strcmp(str_list,"active")) get_list = LIST_CONNECTED;
		else if (!strcmp(str_list,"inactive")) get_list = LIST_DISCONNECTED;
		else if (!strcmp(str_list,"all")) get_list = LIST_ALL;
		else str_list=NULL;
	}
	if (!str_list) str_list = "all";
	//
	//
	struct cacheserver_data *cache = NULL;
	if (get_id) {
		cache = getcacheserverbyid(get_id);
		if (!cache) return;
	}

	tcp_init(&tcpbuf);
	tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok) );
	if (get_action==0) {
		tcp_write(&tcpbuf, sock, http_html, strlen(http_html) );
		tcp_write(&tcpbuf, sock, http_head, strlen(http_head) );
		sprintf( http_buf, html_title, cfg.http.title, "Cache"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_write(&tcpbuf, sock, http_link, strlen(http_link) );
		tcp_write(&tcpbuf, sock, http_style, strlen(http_style) );
		// JS
		tcp_write(&tcpbuf, sock, http_javascript, strlen(http_javascript) );
        tcp_writestr(&tcpbuf, sock, "\n<script type='text/javascript'>");
		// ACTIONS REQUEST
		tcp_writestr(&tcpbuf, sock, "\nfunction imgrequest( url, el )\n{\n	var httpRequest;\n	try { httpRequest = new XMLHttpRequest(); }\n	catch (trymicrosoft) { try { httpRequest = new ActiveXObject('Msxml2.XMLHTTP'); } catch (oldermicrosoft) { try { httpRequest = new ActiveXObject('Microsoft.XMLHTTP'); } catch(failed) { httpRequest = false; } } }\n	if (!httpRequest) { alert('Your browser does not support Ajax.'); return false; }\n	if ( typeof(el)!='undefined' ) {\n		el.onclick = null;\n		el.style.opacity = '0.7';\n		httpRequest.onreadystatechange = function()\n		{\n			if (httpRequest.readyState == 4) if (httpRequest.status == 200) el.style.opacity = '0.3';\n		}\n	}\n	httpRequest.open('GET', url, true);\n	httpRequest.send(null);\n}\n");
		// UPD ROW
		tcp_writestr(&tcpbuf, sock, "\nfunction xmlupdateRow( xmlDoc, id )\n{\n	var row = document.getElementById(id);\n	row.cells.item(0).innerHTML = xmlDoc.getElementsByTagName('c0')[0].childNodes[0].nodeValue;\n	row.cells.item(1).innerHTML = xmlDoc.getElementsByTagName('c1')[0].childNodes[0].nodeValue;\n	row.cells.item(2).innerHTML = xmlDoc.getElementsByTagName('c2')[0].childNodes[0].nodeValue;\n	row.cells.item(3).className = xmlDoc.getElementsByTagName('c3_c')[0].childNodes[0].nodeValue;\n	row.cells.item(3).innerHTML = xmlDoc.getElementsByTagName('c3')[0].childNodes[0].nodeValue;\n	row.cells.item(4).innerHTML = xmlDoc.getElementsByTagName('c4')[0].childNodes[0].nodeValue;\n	row.cells.item(5).innerHTML = xmlDoc.getElementsByTagName('c5')[0].childNodes[0].nodeValue;\n	row.cells.item(6).innerHTML = xmlDoc.getElementsByTagName('c6')[0].childNodes[0].nodeValue;\n	row.cells.item(7).innerHTML = xmlDoc.getElementsByTagName('c7')[0].childNodes[0].nodeValue;\n	row.cells.item(8).innerHTML = xmlDoc.getElementsByTagName('c8')[0].childNodes[0].nodeValue;\n	row.cells.item(9).innerHTML = xmlDoc.getElementsByTagName('c9')[0].childNodes[0].nodeValue;\n	row.cells.item(10).innerHTML = xmlDoc.getElementsByTagName('c10')[0].childNodes[0].nodeValue;\n}\n");
		char url[256];
		sprintf( url, "'/cache?peerid='+idx");
		sprintf( http_buf, HTTP_UPDATE_ROW, url);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		// UPD DIV
		sprintf( url, "/cache?action=div&list=%s", str_list);
		sprintf( http_buf, HTTP_UPDATE_DIV, cfg.http.autorefresh*1000, url);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		//
		tcp_writestr(&tcpbuf, sock, "\nfunction start()\n{\n	setautorefresh(autorefresh);\n}");
		tcp_writestr(&tcpbuf, sock, "\n</script>\n");
		tcp_write(&tcpbuf, sock, http_head_, strlen(http_head_) );
		tcp_writestr(&tcpbuf, sock, "<body onload=\"start();\">");
		tcp_write_menu(&tcpbuf, sock,PAGE_CACHE);
		// Info do servico local (v1.51)
		{
			int itotal, iactive;
			total_cache_peers( &itotal, &iactive );
			http_service_open(&tcpbuf, sock, "Cache Server (servico local, UDP)");
			struct cacheserver_data *box = cfg.cache.server;
			while ( box ) {
				int btotal, bactive;
				cache_peers( box, &btotal, &bactive );
				char name[64];
				sprintf( name, "Cache %d", box->id);
				http_service_row(&tcpbuf, sock, name, "MultiCS r1000 v"VERSION_STR, "--", box->port,
					IS_DISABLED(box->flags)?1:0, box->handle>0, btotal);
				box = box->next;
			}
			http_service_close(&tcpbuf, sock);
		}
		// DIV
		tcp_writestr(&tcpbuf, sock, "<div id='mainDiv'>");
	}

	// Buttons
	int total, active;
	tcp_writestr(&tcpbuf, sock, "<select style=\"width:200px;\" onchange=\"parent.location.href='/cache?id='+this.value\">");
	sprintf( http_buf, "<option value=0>ALL (%d)</option>", cfg.cache.totalservers);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	struct cacheserver_data *tmp = cfg.cache.server;
	while (tmp) {
		if (get_id==tmp->id) sprintf( http_buf, "<option value=%d selected>[%d] cache %d</option>",tmp->id,tmp->port, tmp->id );
		else sprintf( http_buf, "<option value=%d>[%d] cache %d</option>",tmp->id,tmp->port, tmp->id );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tmp = tmp->next;
	}
	tcp_writestr(&tcpbuf, sock, "</select> ");
	//
	if (cache) cache_peers( cache, &total, &active ); else total_cache_peers( &total, &active );
	char *class1 = "button"; char *class2 = "sbutton";
	char *class;
	if (get_list==LIST_CONNECTED) class = class2; else class = class1;
	sprintf( http_buf, "<input type=button class=%s onclick=\"parent.location='/cache?id=%d&amp;list=active'\" value='Active Peers (%d)'>", class, get_id, active);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	if (get_list==LIST_DISCONNECTED) class = class2; else class = class1;
	sprintf( http_buf, "<input type=button class=%s onclick=\"parent.location='/cache?id=%d&amp;list=inactive'\" value='Inactive Peers (%d)'>", class, get_id, total-active);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	if (get_list==LIST_ALL) class = class2; else class = class1;
	sprintf( http_buf, " <input type=button class=%s onclick=\"parent.location='/cache?id=%d&amp;list=all'\" value='All Peers (%d)'>", class, get_id, total);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

	// Peers MainTable
	tcp_writestr(&tcpbuf,sock, "\n<table class=maintable width=100%>");
	tcp_writestr(&tcpbuf,sock, "\n<tr><th style='text-align:center'>Client</th><th style='text-align:center'>IP</th><th style='text-align:center'>Protocol</th><th style='text-align:center'>Ping</th><th style='text-align:center'>Requests</th><th style='text-align:center'>Replies</th><th style='text-align:center'>Sent REQ</th><th style='text-align:center'>Sent REP</th><th style='text-align:center'>Cache Hits</th><th style='text-align:center'>Instant Hits</th><th style='text-align:center'>Last Channel</th><th style='text-align:center'>Caid Provide Sid</th><th style='width:110px;min-width:110px;text-align:center'>Actions</th></tr>\n");
	int alt=0;
	if (cache) {
		int total, active;
		cache_peers( cache, &total, &active );
		snprintf( http_buf, sizeof(http_buf),"\n<tr><td class=alt3 colspan=13> cache %d (%d)</td></tr>", cache->id, active); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		peer = cache->peer;
		while (peer) {
			int isactive = isactivepeer(peer);
			if ( (isactive&&(get_list&LIST_CONNECTED)) || (!isactive&&(get_list&LIST_DISCONNECTED)) ) {
				if (alt==1) alt=2; else alt=1;
				getcachecells(peer, cell);
				if (peer->runtime) alt=3;
				snprintf( http_buf, sizeof(http_buf),"<tr id=\"Row%d\" class=\"alt%d row-%s\" onMouseOver='setupdateRow(%d)' onMouseOut='setupdateRow(0)'><td>%s</td><td align=center>%s</td><td align=center>%s</td><td align=center class=\"%s\">%s</td><td align=center>%s</td><td align=center>%s</td><td align=center>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td></tr>\n",peer->id,alt,cell[13],peer->id,cell[0],cell[1],cell[2],cell[13],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11],cell[12]);
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
			peer = peer->next;
		}
		// Total
		cache_peers( cache, &total, &active );
		snprintf( http_buf, sizeof(http_buf),"<tr class=alt3><td align=right>Total</td><td colspan=3>%d</td>",total);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		int totreq = 0;
		int totrepok = 0;
		int tothits = 0;
		int totihits = 0;

		peer = cache->peer;
		while (peer) {
			totreq += peer->reqnb;
			totrepok += peer->repok;
			tothits += peer->hitnb;
			totihits += peer->ihitnb;
			peer = peer->next;
		}
		sprintf( http_buf,"<td>%d</td>",totreq); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		sprintf( http_buf,"<td>%d</td>",totrepok); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		sprintf( http_buf,"<td colspan=2> </td>"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_writeecmdata(&tcpbuf, sock, tothits, cfg.cache.hits);
		tcp_writeecmdata(&tcpbuf, sock, totihits, tothits);
		sprintf( http_buf,"<td> </td></tr>"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
	else {
		cache = cfg.cache.server;
		while (cache) {
			int total, active;
			cache_peers( cache, &total, &active );
			snprintf( http_buf, sizeof(http_buf),"\n<tr><td class=alt3 colspan=13> cache %d (%d)</td></tr>", cache->id, active); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			peer = cache->peer;
			while (peer) {
				int isactive = isactivepeer(peer);
				if ( (isactive&&(get_list&LIST_CONNECTED)) || (!isactive&&(get_list&LIST_DISCONNECTED)) ) {
					if (alt==1) alt=2; else alt=1;
					getcachecells(peer, cell);
					if (peer->runtime) alt=3;
					snprintf( http_buf, sizeof(http_buf),"<tr id=\"Row%d\" class=\"alt%d row-%s\" onMouseOver='setupdateRow(%d)' onMouseOut='setupdateRow(0)'><td>%s</td><td align=center>%s</td><td align=center>%s</td><td align=center class=\"%s\">%s</td><td align=center>%s</td><td align=center>%s</td><td align=center>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td></tr>\n",peer->id,alt,cell[13],peer->id,cell[0],cell[1],cell[2],cell[13],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11],cell[12]);
					tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				}
				peer = peer->next;
			}
			cache = cache->next;
		}

		// Total
		total_cache_peers( &total, &active );
		snprintf( http_buf, sizeof(http_buf),"<tr class=alt3><td align=right>Total</td><td colspan=3>%d</td>",total);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		int totreq = 0;
		int totrepok = 0;
		int tothits = 0;
		int totihits = 0;

		cache = cfg.cache.server;
		while (cache) {
			peer = cache->peer;
			while (peer) {
				totreq += peer->reqnb;
				totrepok += peer->repok;
				tothits += peer->hitnb;
				totihits += peer->ihitnb;
				peer = peer->next;
			}
			cache = cache->next;
		}

		sprintf( http_buf,"<td>%d</td>",totreq); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		sprintf( http_buf,"<td>%d</td>",totrepok); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		sprintf( http_buf,"<td colspan=2> </td>"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_writeecmdata(&tcpbuf, sock, tothits, cfg.cache.hits);
		tcp_writeecmdata(&tcpbuf, sock, totihits, tothits);
		sprintf( http_buf,"<td> </td></tr>"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}


	tcp_writestr(&tcpbuf, sock, "</table>");

	if (get_action==0) {
		tcp_writestr(&tcpbuf, sock, "</div></body></html>");
	}
	tcp_flush(&tcpbuf, sock);
}

struct sms_data *cache_new_sms(char *msg);
void cache_send_sms(struct cachepeer_data *peer, struct sms_data *sms);

///////////////////////////////////////////////////////////////////////////////
void http_send_cache_peer(int sock, http_request *req)
{
	char *str_id = isset_get( req, "id");
	if (!str_id) return; //error
	int get_id = atoi(str_id);
	//
	struct cachepeer_data *peer = getpeerbyid( get_id );
	if (!peer) {
		http_send_redirect(sock, "/cache");
		return;
	}
	// Action
	char *str_action = isset_get( req, "action");
	int get_action = 0;
	if (str_action) {
		if (!strcmp(str_action,"div")) get_action = 1;
		else if (!strcmp(str_action,"row")) get_action = 2;
		else if (!strcmp(str_action,"disable")) get_action = 3;
		else if (!strcmp(str_action,"enable")) get_action = 4;
		else if (!strcmp(str_action,"status")) get_action = 5;
		else if (!strcmp(str_action,"dbginfo")) get_action = 8;
		else if (!strcmp(str_action,"sms")) get_action = 10;
		else if (!strcmp(str_action,"delete")) get_action = 9; // fix v1.70.13: faltava -- o botao DEL caia sempre em "page"
		else str_action = NULL;
	}
	if (!str_action) str_action = "page";
	//
	if (get_action==8) {
		char dbg[1024];
		sprintf( dbg, "<div class='dbginfo'><b>%s:%d</b> (id %d) | Ping: %dms | Status: %s | Replies: %d | Hits: %d (%d instant)<br>Flags: 0x%08x | Last ch: %04x:%06x:%04x (%dms) | Program: %s %s</div>",
			peer->host->name, peer->port, peer->id, peer->ping,
			IS_DISABLED(peer->flags)?"DISABLED":"ENABLED",
			peer->repok, peer->hitnb, peer->ihitnb,
			peer->flags, peer->lastcaid, peer->lastprov, peer->lastsid, peer->lastdecodetime,
			peer->program, peer->version);
		http_send_text(sock, dbg);
		return;
	}
	if (get_action==3) {
		peer->flags |= FLAG_DISABLE;
		peer->ping = 0;
		// fix v1.70.13 (#56): persistir no ficheiro -- antes so' alterava FLAG_DISABLE em
		// memoria, nunca comentava a linha no Cache.cfg (o proximo reload reativava o peer).
		{
			char match[160];
			snprintf( match, sizeof(match), "%s %d", peer->host? (char*)peer->host->name : "", peer->port);
			config_line_edit("Cache.cfg", match, 0);
		}
 		http_send_ok(sock);
		return;
	}
	else if (get_action==4) {
		peer->flags &= ~FLAG_DISABLE;
		peer->ping = 0;
		peer->lastpingsent = 0;
		peer->program[0] = 0;
		peer->version[0] = 0;
		// fix v1.70.13 (#56): idem -- persistir a reativacao no Cache.cfg.
		{
			char match[160];
			snprintf( match, sizeof(match), "%s %d", peer->host? (char*)peer->host->name : "", peer->port);
			config_line_edit("Cache.cfg", match, 1);
		}
		http_send_ok(sock);
		return;
	}
	else if (get_action==9) {
		// fix v1.70.13 (#56): DEL do Cache Peer nunca funcionava -- "delete" nao era um
		// action reconhecido, caia sempre em "page" (devolvia HTML em vez de OK/erro).
		peer->flags |= (FLAG_DELETE|FLAG_DISABLE);
		{
			char match[160];
			snprintf( match, sizeof(match), "%s %d", peer->host? (char*)peer->host->name : "", peer->port);
			config_line_edit("Cache.cfg", match, 2);
		}
		http_send_ok(sock);
		return;
	}
	else if (get_action==5) {
		if ( peer->ping>0 ) http_send_text(sock,"active"); else http_send_text(sock,"inactive");
		return;
	}
	else if (get_action==10) {
		// Terminate the string
		req->dbf.data[req->dbf.datasize] = 0;
		char *msg = strstr( (char*)req->dbf.data, "\r\n\r\n" );
		if (msg) {
			// Check Length
			int len = strlen(msg);
			if (len<2) return;
			if (len>1000) msg[1000] = 0;
			// Create MSG
			struct sms_data *sms = cache_new_sms(msg+4);
			cache_send_sms( peer, sms);
			// Wait ACK
			sleep(1);
			if (sms->status&2) {
				http_send_ok(sock);
				return;
			}
		}
		return;
	}


	char http_buf[2048];
	struct tcp_buffer_data tcpbuf;

	tcp_init(&tcpbuf);
	tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok) ); // header tambem no div (XHR exige status line)
	if (!get_action) {
		tcp_write(&tcpbuf, sock, http_html, strlen(http_html) );
		tcp_write(&tcpbuf, sock, http_head, strlen(http_head) );
		sprintf( http_buf, html_title, cfg.http.title, " Cache Peer"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_write(&tcpbuf, sock, http_link, strlen(http_link) );
		tcp_write(&tcpbuf, sock, http_style, strlen(http_style) );

		// JS
		tcp_write(&tcpbuf, sock, http_javascript, strlen(http_javascript) );
        tcp_writestr(&tcpbuf, sock, "\n<script type='text/javascript'>");
		// ACTIONS REQUEST
		tcp_writestr(&tcpbuf, sock, "\nfunction smsrequest( peerid , button )\n{\n	msg = document.getElementById('message').value;\n	if (msg=='') return;\n	var httpRequest;\n	try { httpRequest = new XMLHttpRequest(); }\n	catch (trymicrosoft) { try { httpRequest = new ActiveXObject('Msxml2.XMLHTTP'); } catch (oldermicrosoft) { try { httpRequest = new ActiveXObject('Microsoft.XMLHTTP'); } catch(failed) { httpRequest = false; } } }\n	if (!httpRequest) { alert('Your browser does not support Ajax.'); return false; }\n	button.disabled = true;\n	mydiv = document.getElementById('smsdiv');\n	mydiv.innerHTML = 'Sending message to peer...';\n	clearTimeout(tautorefresh);\n	httpRequest.onreadystatechange = function()\n	{\n		if (httpRequest.readyState == 4) {\n			if (httpRequest.status == 200) {\n				mydiv.innerHTML = 'Message Sent Successfully';\n				document.getElementById('message').value = '';\n			}\n			else mydiv.innerHTML = 'Failed to send message';\n			button.disabled = false;\n			if (!autorefresh) autorefresh = 3000;\n			updateDiv();\n		}\n	}\n	httpRequest.open('POST', '/cachepeer?action=sms&id='+peerid, true);\n	httpRequest.send( msg );\n}\n");
		// UPD DIV
		char url[255];
		sprintf( url, "/cachepeer?id=%d&action=div", peer->id);
		sprintf( http_buf, HTTP_UPDATE_DIV, cfg.http.autorefresh*1000, url);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		//
		tcp_writestr(&tcpbuf, sock, "\n</script>\n");
		tcp_write(&tcpbuf, sock, http_head_, strlen(http_head_) );
		tcp_writestr(&tcpbuf, sock, "<body>");
		tcp_write_menu(&tcpbuf, sock,0);
		//
		tcp_writestr(&tcpbuf, sock, "<table style='padding:0px; margin:0px;' width='100%'><tbody>");
		tcp_writestr(&tcpbuf, sock, "<tr><td style='vertical-align:top; width:400px;'>");
		// Peer Infos
		tcp_writestr(&tcpbuf, sock, "<table class='infotable'><tbody><tr><th colspan=2>Cache Peer Informations</th></tr>");
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Host:Port</td><td class=right>%s:%d</td></tr>", peer->host->name, peer->port); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		if (peer->cards[0]) {
			tcp_writestr(&tcpbuf, sock, "<tr><td class=left>Card list</td><td class=right><select>");
			int i;
			for (i=0; i<1024; i++) {
				if (!peer->cards[i]) break;
				if ( (peer->cards[i]>>24)==5 )
					sprintf( http_buf,"<option>0500:%06x</option>", peer->cards[i]&0xffffff);
				else
					sprintf( http_buf,"<option>%04x:%06x</option>", peer->cards[i]>>16, peer->cards[i]&0xffff);
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
			tcp_writestr(&tcpbuf, sock, "</select></td></tr>");
		}
		tcp_writestr(&tcpbuf, sock, "</tbody></table>");

		// Stat
		tcp_writestr(&tcpbuf, sock, "<br><table class='infotable'><tbody><tr><th colspan=2>Peer Statistics</th></tr>");
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Total Sent Requests</td><td class=right>%d</td></tr>", peer->sentreq);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Total Sent Replies</td><td class=right>%d</td></tr>", peer->sentrep);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Total Received Requests</td><td class=right>%d</td></tr>", peer->reqnb);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Total Received Replies</td><td class=right>%d</td></tr>", peer->repok);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Total Cache Hits</td><td class=right>%d</td></tr>", peer->hitnb);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_writestr(&tcpbuf, sock, "</tbody></table>");

		// Profiles Hits
		tcp_writestr(&tcpbuf, sock, "<br><table class='infotable'><tbody><tr><th colspan=2>Profiles Hits</th></tr>");
		int i;
		for(i=0; i<MAX_CSPORTS; i++) {
			if (!peer->csporthit[i].csid) break;
			struct cardserver_data *cs = getcsbyid(peer->csporthit[i].csid);
			if (!cs) continue;
			snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>%s</td><td class=right>%d</td></tr>", cs->name,peer->csporthit[i].hits);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		}
		tcp_writestr(&tcpbuf, sock, "</tbody></table>");
		tcp_writestr(&tcpbuf, sock, "</td><td style='vertical-align:top;'>");
		// Messages
		tcp_writestr(&tcpbuf, sock, "<table class='infotable' width=100%><tr><th colspan=2>Send Message</td></tr><tr>");
		tcp_writestr(&tcpbuf, sock, "<td><textarea id='message' name='message' style='width:100%; height:50px;'></textarea></td>");
		sprintf( http_buf,"<td width=150px align=center><input type=button style='width=120px' value='Send Message' onclick='smsrequest(%d, this)'><br><div id=smsdiv></div></td>", peer->id);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_writestr(&tcpbuf, sock, "</tr><tr><td colspan=2>");
		tcp_writestr(&tcpbuf, sock, "<div id=mainDiv>");
	}
	if (peer->sms) {
		struct sms_data *sms = peer->sms;
		while (sms) {
			// Get Time
			char timebuf [80];
			struct tm * timeinfo = localtime (&sms->rawtime);
			strftime (timebuf,80,"%x %X",timeinfo);
			//
			char *color;
			if (sms->status&1) {
				if (sms->status&2) color = "blue"; else color = "grey";
			}
			else {
				if (sms->status&2) color = "green"; else color = "red";
				sms->status = 2;
			}
			//
			sprintf( http_buf,"<font color=%s><pre>-----[%s]-------\n%s</pre></font>", color, timebuf, sms->msg);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			sms = sms->next;
		}
	}

	if (!get_action) {
		tcp_writestr(&tcpbuf, sock, "</div></td></tr></table> </td></tr></table></body></html>");
	}
	tcp_flush(&tcpbuf, sock);
}


///////////////////////////////////////////////////////////////////////////////

///////////////////////////////////////////////////////////////////////////////
void getprofilecells(struct cardserver_data *cs, char cell[13][8192])
{
	char temp[2048];
	// CELL0 # Profile name + ponto de estado (v1.51)
	{
		const char *dotc = "o";
		if (cs->flags&FLAG_DISABLE) dotc = "r";
		else if (cs->newcamd.handle>0) {
			int n = cs->ecmaccepted ? (cs->ecmok*100)/cs->ecmaccepted : 0;
			dotc = n>=90 ? "g" : (n>=60 ? "a" : "r");
		}
		sprintf( cell[0],"<span class='dot %s'></span><a href=\"/profile?id=%d\">%s</a>", dotc, cs->id, cs->name);
	}
	// CELL1 # Port
	sprintf( cell[1],"<a href=\"/newcamd?pid=%d\">%d</a>", cs->id, cs->newcamd.port); 
	if (cs->newcamd.handle>0) sprintf( cell[10],"online"); else sprintf( cell[10],"offline"); 
	// CELL2 # Ecm Time
	if (cs->ecmok) sprintf( cell[2],"%d ms",(cs->ecmoktime/cs->ecmok) ); else sprintf( cell[2],"-- ms");

	// CELL3 # TotalECM
	int ecmnb = cs->ecmaccepted+cs->ecmdenied;
	sprintf( cell[3], "%d", ecmnb );
	// CELL4 # AcceptedECM
	getstatcell( cs->ecmaccepted, ecmnb, cell[4] );
	// CELL5 # ECM OK
	getstatcell( cs->ecmok, cs->ecmaccepted, cell[5] );
	// CELL6 # CacheHits (cache + cacheex somados - 1 barra so)
#ifdef CACHEEX
	getstatcell( cs->hits.csp + cs->hits.cacheex, cs->ecmok, cell[6] );
#else
	getstatcell( cs->hits.csp, cs->ecmok, cell[6] );
#endif
	// CELL7 # Cache iHits (idem)
#ifdef CACHEEX
	getstatcell( cs->hits.instant.csp + cs->hits.instant.cacheex, cs->hits.csp + cs->hits.cacheex, cell[7] );
#else
	getstatcell( cs->hits.instant.csp, cs->hits.csp, cell[7] );
#endif
	// CELL8 # Clients
	int i=0;
	int j=0;
	struct cs_client_data *usr = cs->newcamd.client;
	while (usr) {
		i++;
		if (usr->handle>0) j++;
		usr = usr->next;
	}
	getstatcell2(j,i,cell[8]);
	// CELL9 # Caid (coluna propria)
	sprintf( cell[9], "<b>%04X</b>", cs->card.caid );
	// CELL11 # Ident Provider (so os idents)
	cell[11][0] = 0;
	sprintf( cell[11], "%06x", cs->card.prov[0].id);
	for(i=1; i<cs->card.nbprov; i++) {
		sprintf( temp,", %06x",cs->card.prov[i].id);
		if ( (strlen(cell[11])+strlen(temp)) < (sizeof(cell[11])-16) ) strcat( cell[11], temp );
	}

	// CELL12 # Actions (ON/OFF do perfil)
	cell[12][0] = 0;
	if (cs->flags&FLAG_DISABLE) {
		sprintf( cell[12], "<span class='icobtn on' title='Enable' onclick=\"imgrequest('/profile?id=%d&action=enable',this);setTimeout('updateDiv()',3000);setTimeout('updateDiv()',6000);setTimeout('updateDiv()',9000)\">ON</span>",cs->id);
	}
	else {
		sprintf( cell[12], "<span class='icobtn off' title='Disable (comments the profile out in profiles.cfg)' onclick=\"imgrequest('/profile?id=%d&action=off',this);setTimeout('updateDiv()',3000);setTimeout('updateDiv()',6000);setTimeout('updateDiv()',9000)\">OFF</span>",cs->id);
	}
}


#define PFILE_MAX (1024*1024)
static char pfilebuf[PFILE_MAX+1];
static pthread_mutex_t pfile_mutex = PTHREAD_MUTEX_INITIALIZER;

// comenta (on=0) ou descomenta (on=1) a seccao [name] no profiles.cfg.
// Escreve em-place: o reload e feito pela thread de config (inotify).
int profile_config_toggle(char *name, int on)
{
	char *fname = NULL;
	struct filename_data *fs = cfg.files;
	while (fs) {
		if (strstr(fs->name,"profiles.cfg")) { fname = fs->name; break; }
		fs = fs->next;
	}
	if (!fname) return -1;
	pthread_mutex_lock(&pfile_mutex);
	FILE *fp = fopen(fname, "r");
	if (!fp) { pthread_mutex_unlock(&pfile_mutex); return -1; }
	int size = (int)fread(pfilebuf, 1, PFILE_MAX, fp);
	fclose(fp);
	if ((size<=0)||(size>=PFILE_MAX)) { pthread_mutex_unlock(&pfile_mutex); return -1; }
	pfilebuf[size] = 0;

	FILE *fo = fopen(fname, "w");
	if (!fo) { pthread_mutex_unlock(&pfile_mutex); return -1; }

	char *p = pfilebuf;
	int intarget = 0;
	while (*p) {
		char *start = p;
		while (*p && *p!='\n') p++;
		int hasnl = (*p=='\n');
		char *eol = p;
		if (*p) p++;
		*eol = 0;
		char *q = start;
		while (*q==' '||*q=='\t') q++;
		char *after = q;
		while (*after=='#') after++;
		while (*after==' '||*after=='\t') after++;
		if (*after=='[') {
			char secname[128] = "";
			char *a = after+1;
			int n = 0;
			while (*a && *a!=']' && n<120) secname[n++] = *a++;
			secname[n] = 0;
			if (!strcmp(secname, name)) intarget = on ? 2 : 1;
			else intarget = 0;
		}
		if (intarget==1) {
			if (*start!='#') fwrite("#",1,1,fo);
			fwrite(start,1,strlen(start),fo);
		}
		else if (intarget==2) {
			char *w = start;
			if (*w=='#') w++;
			while (*w==' '||*w=='\t') w++;
			fwrite(w,1,strlen(w),fo);
		}
		else fwrite(start,1,strlen(start),fo);
		if (hasnl) fwrite("\n",1,1,fo);
	}
	fclose(fo);
	pthread_mutex_unlock(&pfile_mutex);
	mlogf(LOGINFO, DBG_HTTP, " http: profile '%s' %s no %s (reload automatico)\n", name, on?"ativado":"desativado", fname);
	return 0;
}

// v1.51: edicao generica de linhas de config por substring (persistente)
// action: 0=comentar (OFF), 1=descomentar (ON), 2=remover (DELETE)
// match: substring unica que identifica a linha (ex: "USER: vumeo", "203.0.113.10 3000")
// fix v1.70.13 (#56): algumas instalacoes guardam cada tipo de linha (F:/MG:/etc) num
// ficheiro com nome proprio (ex: "clientes_cccam.cfg", "clientes_mgcamd.cfg" nos
// configs_exemplos mais recentes) em vez do antigo ficheiro unico "...Clients.cfg" --
// o lookup antigo (so' por NOME de ficheiro) nesse caso nunca encontrava o ficheiro certo
// e o save/enable/disable/delete ficava silenciosamente sem efeito (devolvia OK na mesma).
// Procura agora em TODOS os ficheiros incluidos qual contem mesmo a linha 'match' (por
// CONTEUDO); so' se nenhum tiver devolve NULL (quem chamar cai no lookup por nome, como
// fallback, igual ao comportamento antigo -- preciso p/ o caso de ACRESCENTAR uma linha
// nova que ainda nao existe em lado nenhum).
// fix v1.70.14: o match das linhas de CLIENTE ("F: x", "MG: x", "USER: x", "CS378X USER: x",
// "CAMD35 USER: x") passa a ser ANCORADO ao inicio da linha (opcionalmente precedido de um
// '#' colado = linha desativada pela GUI). Antes era strstr em qualquer sitio da linha, o que
// fazia "USER: x" apanhar tambem "CS378X USER: x"/"CAMD35 USER: x" e linhas de exemplo
// comentadas ("#   F: jose ..."), editando/apagando a linha errada. Os restantes matches
// (ex: "host porta" dos servers/peers) mantem o comportamento antigo (substring).
static int cfg_match_is_keyed(const char *match)
{
	static const char *kw[] = { "CS378X USER: ", "CAMD35 USER: ", "USER: ", "MG: ", "F: ", NULL };
	int i;
	for (i=0; kw[i]; i++) if (!strncmp(match, kw[i], strlen(kw[i]))) return 1;
	return 0;
}

static int cfg_line_matches(const char *line, const char *match)
{
	if (!cfg_match_is_keyed(match)) return strstr(line, match)!=NULL;
	const char *q = line;
	while (*q==' '||*q=='\t') q++;
	if (*q=='#') q++;
	size_t ml = strlen(match);
	if (strncmp(q, match, ml)) return 0;
	char c = q[ml];
	return (c==0||c==' '||c=='\t'||c=='\r'||c=='{');
}

// true se ALGUMA linha do buffer 'buf' (modificado: '\n' -> 0) casa com 'match'
static int cfg_buf_has_match(char *buf, const char *match)
{
	char *p = buf;
	while (*p) {
		char *start = p;
		while (*p && *p!='\n') p++;
		int more = (*p=='\n');
		*p = 0;
		if (cfg_line_matches(start, match)) return 1;
		if (!more) break;
		p++;
	}
	return 0;
}

static char *config_find_file_with_match(const char *match)
{
	if (!match || !*match) return NULL;
	char *found = NULL;
	pthread_mutex_lock(&pfile_mutex);
	struct filename_data *fs = cfg.files;
	while (fs) {
		FILE *fp = fopen(fs->name, "r");
		if (fp) {
			int size = (int)fread(pfilebuf, 1, PFILE_MAX, fp);
			fclose(fp);
			if (size>0 && size<PFILE_MAX) {
				pfilebuf[size] = 0;
				if (cfg_buf_has_match(pfilebuf, match)) { found = fs->name; break; }
			}
		}
		fs = fs->next;
	}
	pthread_mutex_unlock(&pfile_mutex);
	return found;
}

// fix v1.70.14: devolve em 'out' a 1a linha real (do ficheiro) que casa com 'match'.
static int cfg_read_matching_line(const char *match, char *out, int outsz)
{
	out[0] = 0;
	char *fname = config_find_file_with_match(match);
	if (!fname) return 0;
	int found = 0;
	pthread_mutex_lock(&pfile_mutex);
	FILE *fp = fopen(fname, "r");
	if (fp) {
		int size = (int)fread(pfilebuf, 1, PFILE_MAX, fp);
		fclose(fp);
		if (size>0 && size<PFILE_MAX) {
			pfilebuf[size] = 0;
			char *p = pfilebuf;
			while (*p) {
				char *start = p;
				while (*p && *p!='\n') p++;
				int more = (*p=='\n');
				*p = 0;
				if (cfg_line_matches(start, match)) {
					int l = (int)strlen(start);
					while (l>0 && (start[l-1]=='\r')) l--;
					if (l>=outsz) l = outsz-1;
					memcpy(out, start, l); out[l] = 0;
					found = 1;
					break;
				}
				if (!more) break;
				p++;
			}
		}
	}
	pthread_mutex_unlock(&pfile_mutex);
	return found;
}

int config_line_edit(char *filestr, char *match, int action)
{
	char *fname = config_find_file_with_match(match);
	if (!fname) {
		struct filename_data *fs = cfg.files;
		while (fs) {
			if (strstr(fs->name, filestr)) { fname = fs->name; break; }
			fs = fs->next;
		}
	}
	if (!fname || !match) return -1;
	pthread_mutex_lock(&pfile_mutex);
	FILE *fp = fopen(fname, "r");
	if (!fp) { pthread_mutex_unlock(&pfile_mutex); return -1; }
	int size = (int)fread(pfilebuf, 1, PFILE_MAX, fp);
	fclose(fp);
	if ((size<=0)||(size>=PFILE_MAX)) { pthread_mutex_unlock(&pfile_mutex); return -1; }
	pfilebuf[size] = 0;

	FILE *fo = fopen(fname, "w");
	if (!fo) { pthread_mutex_unlock(&pfile_mutex); return -1; }

	char *p = pfilebuf;
	while (*p) {
		char *start = p;
		while (*p && *p!='\n') p++;
		int hasnl = (*p=='\n');
		char *eol = p;
		if (*p) p++;
		*eol = 0;
		int ismatch = cfg_line_matches(start, match);
		if (ismatch && action==2) {
			// remover a linha
		}
		else if (ismatch && action==0) {
			if (start[0]!='#') fwrite("#",1,1,fo);
			fwrite(start,1,strlen(start),fo);
		}
		else if (ismatch && action==1) {
			char *w = start;
			while (*w==' '||*w=='\t') w++;
			if (*w=='#') { w++; while (*w==' '||*w=='\t') w++; }
			fwrite(w,1,strlen(w),fo);
		}
		else fwrite(start,1,strlen(start),fo);
		if (hasnl) fwrite("\n",1,1,fo);
	}
	fclose(fo);
	pthread_mutex_unlock(&pfile_mutex);
	mlogf(LOGINFO, DBG_HTTP, " http: linha '%s' %s no %s (reload automatico)\n", match, action==2?"removida":(action?"ativada":"desativada"), fname);
	return 0;
}

// v1.61: substitui a linha que contem 'match' por 'newline' (se nao encontrar, acrescenta no fim)
int config_line_replace(char *filestr, char *match, const char *newline)
{
	// fix v1.70.13 (#56): ver nota em config_find_file_with_match() acima de config_line_edit().
	char *fname = config_find_file_with_match(match);
	if (!fname) {
		struct filename_data *fs = cfg.files;
		while (fs) {
			if (strstr(fs->name, filestr)) { fname = fs->name; break; }
			fs = fs->next;
		}
	}
	if (!fname || !match || !newline) return -1;
	pthread_mutex_lock(&pfile_mutex);
	FILE *fp = fopen(fname, "r");
	if (!fp) { pthread_mutex_unlock(&pfile_mutex); return -1; }
	int size = (int)fread(pfilebuf, 1, PFILE_MAX, fp);
	fclose(fp);
	if ((size<=0)||(size>=PFILE_MAX)) { pthread_mutex_unlock(&pfile_mutex); return -1; }
	pfilebuf[size] = 0;
	FILE *fo = fopen(fname, "w");
	if (!fo) { pthread_mutex_unlock(&pfile_mutex); return -1; }
	char *p = pfilebuf;
	int replaced = 0;
	while (*p) {
		char *start = p;
		while (*p && *p!='\n') p++;
		int hasnl = (*p=='\n');
		char *eol = p;
		if (*p) p++;
		*eol = 0;
		if (!replaced && cfg_line_matches(start, match)) {
			fwrite(newline,1,strlen(newline),fo);
			replaced = 1;
		}
		else fwrite(start,1,strlen(start),fo);
		if (hasnl) fwrite("\n",1,1,fo);
	}
	if (!replaced) {
		fwrite(newline,1,strlen(newline),fo);
		fwrite("\n",1,1,fo);
	}
	fclose(fo);
	pthread_mutex_unlock(&pfile_mutex);
	mlogf(LOGINFO, DBG_HTTP, " http: linha '%s' substituida no %s (reload automatico)\n", match, fname);
	return 0;
}

// fix v1.70.14: le um parametro do save do popup. O parser HTTP so' guarda ate' 20 parametros,
// com value[512] e path[512] -- um URL de GET acima de ~511 chars era CORTADO EM SILENCIO (opcoes
// gravadas truncadas e as checkboxes/selects, que vao no fim do URL, perdidas, com resposta "OK").
// O popup passou a enviar o save por POST; os valores vem do corpo (req->dbf, dinamico, sem esses
// limites) com decode %XX/'+', e em alternativa da query string (GET curto, compat.).
// Devolve 1 = encontrado (em out), 0 = ausente, -1 = nao cabe em out (nunca trunca).
#define LE_ISHEX(c) (((c)>='0'&&(c)<='9')||((c)>='a'&&(c)<='f')||((c)>='A'&&(c)<='F'))
static int le_param(http_request *req, const char *name, char *out, int outsz)
{
	out[0] = 0;
	int nl = (int)strlen(name);
	if (req->dbf.data && req->dbf.datasize > 1) {
		const char *p = (const char*)req->dbf.data;
		while (*p) {
			const char *e = strchr(p, '&');
			int len = e ? (int)(e-p) : (int)strlen(p);
			if (len > nl && p[nl]=='=' && !strncmp(p, name, nl)) {
				const char *v = p+nl+1, *ve = p+len;
				int o = 0;
				while (v < ve) {
					unsigned char c = (unsigned char)*v;
					if (c=='%' && v+2 < ve && LE_ISHEX(v[1]) && LE_ISHEX(v[2])) {
						char h[3] = { v[1], v[2], 0 };
						c = (unsigned char)strtol(h, NULL, 16);
						v += 3;
					} else {
						if (c=='+') c = ' ';
						v++;
					}
					if (o >= outsz-1) { out[0] = 0; return -1; }
					out[o++] = (char)c;
				}
				out[o] = 0;
				return 1;
			}
			if (!e) break;
			p = e+1;
		}
	}
	char *g = isset_get(req, (char*)name);
	if (g) {
		if ((int)strlen(g) >= outsz) return -1;
		strcpy(out, g);
		return 1;
	}
	return 0;
}

// v1.61: EDIT LINHA - popup com campos (servers e clients)
// fix v1.70.13 (#56): chaves booleanas validas por tipo de linha do popup de Edit -- usadas
// tanto para desenhar os checkboxes como para decidir o que e' aceite do campo oculto 'bool'
// no save. So' estas chaves podem originar um "key=yes;" no ficheiro; o resto e' sempre ignorado.
static int le_bool_is_valid(const char *type, const char *key)
{
	if (!strcmp(type,"server"))
		return !strcmp(key,"nocheck")||!strcmp(key,"nochecksum")||!strcmp(key,"providrewrite")||!strcmp(key,"stealth")||!strcmp(key,"arbiter");
#ifdef CHECK_NEXTDCW
	if (!strcmp(type,"user")||!strcmp(type,"f")||!strcmp(type,"mg")||!strcmp(type,"cs378xc")||!strcmp(type,"camd35c"))
		return !strcmp(key,"dcwcheck");
#endif
	if (!strcmp(type,"peer"))
		return !strcmp(key,"csp")||!strcmp(key,"autoadd")||!strcmp(key,"sendreq")||!strcmp(key,"sendrep")||!strcmp(key,"fwd");
	return 0;
}

// fix v1.70.13 (#56): tipos cujo parser NAO tem fallback seguro para chaves desconhecidas no
// bloco "{ }" (Servers, clientes CS378X/CAMD35 e Cache Peer -- ver config.c: parse_server_data
// e os blocos CS378X/CAMD35 USER: / CACHE PEER: nao tem "else" generico). Nestes, uma chave
// gravada que o parser nao reconheca faz o resto da linha (e por vezes do ficheiro) ficar mal
// interpretada daí em diante. Para estes tipos o campo livre "Outras opcoes" e' filtrado por whitelist.
static int le_type_is_unsafe(const char *type)
{
	return !strcmp(type,"server")||!strcmp(type,"cs378xc")||!strcmp(type,"camd35c")||!strcmp(type,"peer");
}

// fix v1.70.13 (#56): chaves nao-booleanas aceites no campo livre "Outras opcoes" dos tipos
// "inseguros" (ver le_type_is_unsafe). Fiel ao que cada parser realmente reconhece em config.c.
static int le_freetext_is_valid(const char *type, const char *key)
{
	if (!strcmp(type,"server")) {
		if (!strcmp(key,"hop")||!strcmp(key,"budget_max")||!strcmp(key,"budget_group")||!strcmp(key,"budget_ask")||!strcmp(key,"profiles")) return 1;
		// fix v1.70.14: faltavam chaves que o parser (config.c parse_server_data) aceita de facto --
		// sem 'name' o popup apagava o nome do reader ao gravar sem alteracoes.
		if (!strcmp(key,"name")||!strcmp(key,"sids")||!strcmp(key,"shares")||!strcmp(key,"priority")||!strcmp(key,"type")) return 1;
#ifdef CACHEEX
		if (!strcmp(key,"cacheex_mode")||!strcmp(key,"cacheex_maxhop")||!strcmp(key,"cacheex_forward")) return 1;
#endif
		return 0;
	}
	if (!strcmp(type,"cs378xc")||!strcmp(type,"camd35c")) {
		if (!strcmp(key,"profiles")||!strcmp(key,"shares")) return 1;
#ifdef CACHEEX
		if (!strcmp(key,"cacheex_mode")) return 1;
#endif
		return 0;
	}
	if (!strcmp(type,"peer")) return !strcmp(key,"shares");
	return 0;
}

// fix v1.70.13 (#56): valida (e reescreve de forma canonica) o conteudo do campo livre
// "Outras opcoes" para um tipo "inseguro". Devolve 1 e preenche 'out' se tudo for valido;
// devolve 0 e preenche 'badkey' com a 1a chave desconhecida, sem gravar nada, caso contrario.
static int le_validate_freetext(const char *type, const char *in, char *out, int outsz, char *badkey, int badkeysz)
{
	out[0] = 0;
	int outlen = 0;
	const char *p = in;
	while (*p) {
		while (*p==' '||*p=='\t'||*p=='{'||*p=='}'||*p=='\r'||*p=='\n') p++;
		if (!*p) break;
		const char *eq = strchr(p,'=');
		if (!eq) break; // resto nao e' um par key=value -- ignora e termina
		// fix v1.70.14: ';' dentro de aspas (ex: name="A;B") faz parte do valor, nao termina o token
		const char *semi = NULL;
		{ int inq = 0; const char *q; for (q=p; *q; q++) { if (*q=='"') inq = !inq; else if (*q==';' && !inq) { semi = q; break; } } }
		if (semi && eq>semi) break; // ';' antes do '=' -- token mal formado, termina
		int klen = (int)(eq-p);
		while (klen>0 && (p[klen-1]==' '||p[klen-1]=='\t')) klen--;
		char key[64];
		if (klen<=0 || klen>=(int)sizeof(key)) break;
		memcpy(key,p,klen); key[klen]=0;
		if (!le_freetext_is_valid(type,key)) {
			strncpy(badkey,key,badkeysz-1); badkey[badkeysz-1]=0;
			return 0;
		}
		const char *vstart = eq+1;
		while (*vstart==' '||*vstart=='\t') vstart++;
		const char *vend = semi ? semi : (p+strlen(p));
		while (vend>vstart && (vend[-1]==' '||vend[-1]=='\t')) vend--;
		int vlen = (int)(vend-vstart);
		if (vlen<0) vlen = 0;
		if (outlen + klen + vlen + 4 >= outsz) break; // sem espaco -- corta por seguranca
		outlen += sprintf(out+outlen, "%s=%.*s; ", key, vlen, vstart);
		p = semi ? semi+1 : vend;
	}
	return 1;
}

// fix v1.70.14: separa uma linha real de cliente "KEYWORD: user pass [posicionais] { opcoes }"
// em 'pos' (texto entre a password e o '{', ex: o numero de reshare das F-lines) e 'blk'
// (conteudo entre '{' e '}'). Usado para PRE-CARREGAR as opcoes existentes no popup e para as
// PRESERVAR no save (antes o campo vinha vazio e gravar apagava tudo o que a linha tinha).
static void le_split_client_line(const char *line, char *pos, int possz, char *blk, int blksz)
{
	pos[0] = blk[0] = 0;
	const char *p = line;
	while (*p==' '||*p=='\t') p++;
	if (*p=='#') p++;
	const char *colon = strchr(p, ':');
	if (!colon) return;
	p = colon+1;
	int tok;
	for (tok=0; tok<2; tok++) { // user, pass
		while (*p==' '||*p=='\t') p++;
		if (*p=='"') { p++; while (*p && *p!='"') p++; if (*p=='"') p++; }
		else while (*p && *p!=' ' && *p!='\t' && *p!='{') p++;
	}
	const char *br = strchr(p, '{');
	const char *pe = br ? br : p+strlen(p);
	while (p<pe && (*p==' '||*p=='\t')) p++;
	while (pe>p && (pe[-1]==' '||pe[-1]=='\t'||pe[-1]=='\r')) pe--;
	int pl = (int)(pe-p);
	if (pl>=possz) pl = possz-1;
	if (pl>0) { memcpy(pos, p, pl); pos[pl] = 0; }
	if (br) {
		const char *bs = br+1;
		const char *be = strrchr(br, '}');
		if (!be) be = br+strlen(br);
		while (bs<be && (*bs==' '||*bs=='\t')) bs++;
		while (be>bs && (be[-1]==' '||be[-1]=='\t'||be[-1]=='\r')) be--;
		int bl = (int)(be-bs);
		if (bl>=blksz) bl = blksz-1;
		if (bl>0) { memcpy(blk, bs, bl); blk[bl] = 0; }
	}
}

// fix v1.70.14: percorre os segmentos "chave=valor" (separados por ';' fora de aspas) de um
// bloco de opcoes; copia para 'rest' todos EXCEPTO k1/k2 (que sao controlados por checkbox/select
// no popup) e devolve em v1/v2 o valor dessas duas chaves, se existirem. Chaves "{"/"}" soltas
// nas pontas sao ignoradas.
static void le_blk_filter(const char *blk, const char *k1, const char *k2, char *rest, int restsz, char *v1, int v1sz, char *v2, int v2sz)
{
	rest[0] = 0;
	if (v1 && v1sz>0) v1[0] = 0;
	if (v2 && v2sz>0) v2[0] = 0;
	int rl = 0;
	const char *p = blk;
	while (*p) {
		while (*p==' '||*p=='\t'||*p==';'||*p=='\r'||*p=='\n'||*p=='{'||*p=='}') p++;
		if (!*p) break;
		const char *seg = p;
		int inq = 0;
		while (*p && (inq || *p!=';')) { if (*p=='"') inq = !inq; p++; }
		const char *se = p;
		while (se>seg && (se[-1]==' '||se[-1]=='\t'||se[-1]=='}'||se[-1]=='\r')) se--;
		if (se<=seg) continue;
		const char *eq = memchr(seg, '=', se-seg);
		int klen = eq ? (int)(eq-seg) : 0;
		while (klen>0 && (seg[klen-1]==' '||seg[klen-1]=='\t')) klen--;
		int hit = 0;
		int which;
		for (which=0; which<2 && eq; which++) {
			const char *k = which ? k2 : k1;
			char *v = which ? v2 : v1;
			int vsz = which ? v2sz : v1sz;
			if (k && klen==(int)strlen(k) && !strncmp(seg, k, klen)) {
				if (v && vsz>0) {
					const char *vs = eq+1;
					while (vs<se && (*vs==' '||*vs=='\t')) vs++;
					int vl = (int)(se-vs);
					if (vl>=vsz) vl = vsz-1;
					if (vl>0) memcpy(v, vs, vl);
					v[vl>0?vl:0] = 0;
				}
				hit = 1;
				break;
			}
		}
		if (!hit) {
			int sl = (int)(se-seg);
			if (rl + sl + 3 < restsz) {
				memcpy(rest+rl, seg, sl); rl += sl;
				rest[rl++] = ';'; rest[rl++] = ' ';
				rest[rl] = 0;
			}
		}
	}
	while (rl>0 && rest[rl-1]==' ') rest[--rl] = 0;
}

// fix v1.70.14: valor por omissao (global) de 'dcwcheck' para cada tipo de cliente -- o parser
// inicializa cli->dcwcheck com o global do protocolo (F:/MG:/USER:) ou 0 (CS378X/CAMD35).
// So' se grava "dcwcheck=yes|no" na linha quando a checkbox DIFERE deste valor (nunca texto a mais).
#ifdef CHECK_NEXTDCW
static int le_dcwcheck_default(const char *type)
{
	if (!strcmp(type,"user")) return cfg.newcamd.dcwcheck?1:0;
	if (!strcmp(type,"f")) return cfg.cccam.dcwcheck?1:0;
	if (!strcmp(type,"mg")) return cfg.mgcamd.dcwcheck?1:0;
	return 0;
}
#endif

// fix v1.70.14: tipos de cliente que aceitam cacheex_mode (select 0..3 no popup)
static int le_type_has_cacheex_select(const char *type)
{
#ifdef CACHEEX
	return !strcmp(type,"f")||!strcmp(type,"cs378xc")||!strcmp(type,"camd35c");
#else
	return 0;
#endif
}

// fix v1.70.14: valor do select 'key' na string "k1:v1,k2:v2" enviada pelo browser; -1 se ausente
static int le_enum_get(const char *s, const char *key)
{
	char pat[64];
	if (!s) return -1;
	snprintf(pat, sizeof(pat), "%s:", key);
	const char *p = strstr(s, pat);
	if (!p) return -1;
	if (p!=s && p[-1]!=',') return -1;
	p += strlen(pat);
	if (*p<'0' || *p>'9') return -1;
	return atoi(p);
}

// fix v1.70.13 (#56): true se 'key' estiver presente na lista CSV (',k1,k2,...,') de chaves
// de checkbox marcadas, enviada pelo browser no save.
static int le_bool_checked(const char *csv, const char *key)
{
	char pat[80];
	if (!csv || !csv[0]) return 0;
	snprintf(pat, sizeof(pat), ",%s,", key);
	return strstr(csv, pat)!=NULL;
}

void http_send_lineedit(int sock, http_request *req)
{
	char http_buf[16384]; // fix v1.70.14: era 2048 -- opcoes longas (ex: sids=) eram truncadas
	struct tcp_buffer_data tcpbuf;
	char *str_action = isset_get(req, "action");
	if (!str_action) { http_send_text(sock, "?"); return; }

	char *str_type = isset_get(req, "type");
	char *str_id = isset_get(req, "id");
	const char *type = str_type ? str_type : "server";
	int id = str_id ? atoi(str_id) : 0;

	if (!strcmp(str_action, "form")) {
		char host[128], user[64], pass[64], key[64], opts[2048], oldmatch[256]; // fix v1.70.14: opts era 640
		host[0]=user[0]=pass[0]=key[0]=opts[0]=oldmatch[0]=0;
		int port = 0;
		int isserver = !strcmp(type,"server");
		int ispeer = !strcmp(type,"peer");
		char proto[16];
		strcpy(proto, isserver ? "cccam" : "user");
		tcp_init(&tcpbuf);

		// fix v1.70.13 (#56): estado atual das checkboxes booleanas deste tipo (lido
		// diretamente da struct em memoria, nunca do texto do ficheiro).
		int b_nocheck=0,b_nochecksum=0,b_providrewrite=0,b_stealth=0,b_arbiter=0,b_dcwcheck=0;
		int b_csp=0,b_autoadd=0,b_sendreq=0,b_sendrep=0,b_fwd=0,b_fblock0=0;
		int cxmode=0; // fix v1.70.14: cacheex_mode atual (clientes F:/CS378X/CAMD35) para o select
		int toolong=0; // fix v1.70.14: bloco de opcoes real demasiado grande p/ o popup -> recusa abrir

		if (isserver) {
			struct server_data *srv = getsrvbyid(id);
			if (!srv) { http_send_text(sock, "<span class='miss'>Server not found</span>"); return; }
			strcpy(host, srv->host ? (char*)srv->host->name : "");
			strcpy(user, srv->user);
			strcpy(pass, srv->pass);
			port = srv->port;
			if (srv->type==TYPE_NEWCAMD) strcpy(proto,"newcamd");
			else if (srv->type==TYPE_CCCAM) strcpy(proto,"cccam");
			else if (srv->type==TYPE_CS378X) strcpy(proto,"cs378x");
			else if (srv->type==TYPE_CAMD35) strcpy(proto,"camd35");

			else if (srv->type==TYPE_CACHE) strcpy(proto,"cache");
			if (srv->type==TYPE_NEWCAMD) {
				int k=0, i;
				for (i=0;i<14;i++) k += sprintf(key+k, "%s%02X", i?" ":"", srv->key[i]);
			}
			b_nocheck = srv->nocheck?1:0;
			b_nochecksum = srv->nochecksum?1:0;
			b_providrewrite = srv->providrewrite?1:0;
			b_stealth = srv->stealth?1:0;
			b_arbiter = srv->arbiter?1:0;
			{
				// fix v1.70.13: so' as opcoes NAO-booleanas ficam no campo livre -- as 4
				// booleanas (nocheck/providrewrite/stealth/arbiter) passaram a checkbox.
				char *o = opts;
				if (srv->hop) o += sprintf(o, "hop=%d; ", srv->hop);
				if (srv->budget_max) o += sprintf(o, "budget_max=%d; ", srv->budget_max);
				if (srv->budget_group) o += sprintf(o, "budget_group=%d; ", srv->budget_group);
				if (srv->budget_ask) o += sprintf(o, "budget_ask=%d; ", srv->budget_ask);
#ifdef CACHEEX
				if (srv->cacheex_mode) o += sprintf(o, "cacheex_mode=%d; ", srv->cacheex_mode);
#endif
				if (srv->csport[0]) {
					o += sprintf(o, "profiles=%d", srv->csport[0]);
					int i;
					for (i=1;i<MAX_CSPORTS;i++) {
						if (!srv->csport[i]) break;
						o += sprintf(o, ",%d", srv->csport[i]);
					}
					o += sprintf(o, "; ");
				}
			}
			sprintf(oldmatch, "%s %d", host, port);
		}
		else if (!strcmp(type,"user")) {
			struct cs_client_data *cli = getnewcamdclientbyid(id);
			if (!cli) { http_send_text(sock, "<span class='miss'>Client not found</span>"); return; }
			strcpy(user, cli->user); strcpy(pass, cli->pass);
			sprintf(oldmatch, "USER: %s", cli->user);
#ifdef CHECK_NEXTDCW
			b_dcwcheck = cli->dcwcheck?1:0;
#endif
		}
		else if (!strcmp(type,"f")) {
			struct cc_client_data *cli = getcccamclientbyid(id);
			if (!cli) { http_send_text(sock, "<span class='miss'>Client not found</span>"); return; }
			strcpy(user, cli->user); strcpy(pass, cli->pass);
			sprintf(oldmatch, "F: %s", cli->user);
			strcpy(proto,"f");
#ifdef CHECK_NEXTDCW
			b_dcwcheck = cli->dcwcheck?1:0;
#endif
#ifdef CACHEEX
			cxmode = cli->cacheex_mode;
#endif
		}
		else if (!strcmp(type,"mg")) {
			struct mg_client_data *cli = getmgcamdclientbyid(id);
			if (!cli) { http_send_text(sock, "<span class='miss'>Client not found</span>"); return; }
			strcpy(user, cli->user); strcpy(pass, cli->pass);
			sprintf(oldmatch, "MG: %s", cli->user);
			strcpy(proto,"mg"); // fix v1.70.14: antes ficava "user" e o save reescrevia a linha como "USER:"
#ifdef CHECK_NEXTDCW
			b_dcwcheck = cli->dcwcheck?1:0;
#endif
		}
		else if (!strcmp(type,"cs378xc")) {
			struct camd35_client_data *cli = getcs378xclientbyid(id);
			if (!cli) { http_send_text(sock, "<span class='miss'>Client not found</span>"); return; }
			strcpy(user, cli->user); strcpy(pass, cli->pass);
			sprintf(oldmatch, "CS378X USER: %s", cli->user);
			strcpy(proto,"cs378xc"); // fix v1.70.14: idem MG (virava "USER:")
#ifdef CHECK_NEXTDCW
			b_dcwcheck = cli->dcwcheck?1:0;
#endif
#ifdef CACHEEX
			cxmode = cli->cacheex_mode;
#endif
		}
		else if (!strcmp(type,"camd35c")) {
			struct camd35_client_data *cli = getcamd35clientbyid(id);
			if (!cli) { http_send_text(sock, "<span class='miss'>Client not found</span>"); return; }
			strcpy(user, cli->user); strcpy(pass, cli->pass);
			sprintf(oldmatch, "CAMD35 USER: %s", cli->user);
			strcpy(proto,"camd35c"); // fix v1.70.14: idem MG (virava "USER:")
#ifdef CHECK_NEXTDCW
			b_dcwcheck = cli->dcwcheck?1:0;
#endif
#ifdef CACHEEX
			cxmode = cli->cacheex_mode;
#endif
		}
		else if (ispeer) {
			struct cachepeer_data *peer = getpeerbyid(id);
			if (!peer) { http_send_text(sock, "<span class='miss'>Peer not found</span>"); return; }
			strcpy(host, peer->host ? (char*)peer->host->name : "");
			port = peer->port;
			b_csp = peer->csp?1:0;
			b_autoadd = peer->autoadd?1:0;
			b_sendreq = (peer->flags&FLAG_CACHE_SENDREQ)?1:0;
			b_sendrep = (peer->flags&FLAG_CACHE_SENDREP)?1:0;
			b_fwd = peer->fwd?1:0;
			b_fblock0 = peer->fblock0onid?1:0;
			sprintf(oldmatch, "%s %d", host, port);
		}
		else { http_send_text(sock, "<span class='miss'>Tipo desconhecido</span>"); return; }

		// fix v1.70.14: clientes -- PRE-CARREGAR no campo "Outras opcoes" as opcoes reais que a linha
		// ja tem no ficheiro (profiles, name, host, expire, shares, ...), menos as que tem controlo
		// proprio no popup (dcwcheck = checkbox, cacheex_mode = select). Antes o campo vinha vazio e
		// gravar apagava todas as opcoes existentes da linha.
		if (!isserver && !ispeer) {
			char rawline[4096], rpos[200], rblk[2300], rrest[2100];
			if (cfg_read_matching_line(oldmatch, rawline, sizeof(rawline))) {
				if (strlen(rawline) > 3900) toolong = 1;
				le_split_client_line(rawline, rpos, sizeof(rpos), rblk, sizeof(rblk));
				if (strlen(rblk) > 1900) toolong = 1;
				le_blk_filter(rblk, "dcwcheck", "cacheex_mode", rrest, sizeof(rrest), NULL, 0, NULL, 0);
				snprintf(opts, sizeof(opts), "%s", rrest);
			}
		}
		// fix v1.70.14: servidores -- o campo livre era reconstruido a partir da struct (hop/budget/
		// profiles...), por isso opcoes como name="X", sids, priority, shares... nao apareciam e
		// eram APAGADAS ao gravar sem alteracoes. Passa a ler o bloco "{ }" real da linha, menos
		// as 4 chaves que sao checkboxes (nocheck/providrewrite/stealth/arbiter).
		if (isserver) {
			char rawline[4096], rblk[2300], rtmp[2300], rrest[2100];
			if (cfg_read_matching_line(oldmatch, rawline, sizeof(rawline))) {
				char *lb = strchr(rawline, '{');
				rblk[0] = 0;
				if (strlen(rawline) > 3900) toolong = 1;
				if (lb) snprintf(rblk, sizeof(rblk), "%s", lb+1);
				if (strlen(rblk) > 1900) toolong = 1;
				le_blk_filter(rblk, "nocheck", "providrewrite", rtmp, sizeof(rtmp), NULL, 0, NULL, 0);
				le_blk_filter(rtmp, "stealth", "arbiter", rrest, sizeof(rrest), NULL, 0, NULL, 0);
				le_blk_filter(rrest, "nochecksum", "nochecksum", rtmp, sizeof(rtmp), NULL, 0, NULL, 0); // v1.70.18: checkbox "No CW checksum"
				snprintf(rrest, sizeof(rrest), "%s", rtmp);
				snprintf(opts, sizeof(opts), "%s", rrest);
			}
		}

		// escape p/ atributos
		char ehost[300], euser[160], epass[160], ekey[160], eopts[12400], eold[520]; // fix v1.70.14: eopts era 1300
		char *flds[] = { host, user, pass, key, opts, oldmatch };
		char *outs[] = { ehost, euser, epass, ekey, eopts, eold };
		int fi;
		// fix v1.70.14: limite por campo = tamanho real do buffer de saida (antes: 1199 para todos,
		// acima do tamanho de ehost/euser/epass/ekey) e, se o escape nao couber, o popup recusa abrir
		// em vez de mostrar/gravar texto truncado (truncar = corromper a linha ao gravar).
		static const int elim[6] = { 280, 140, 140, 140, 12300, 500 };
		int etrunc = 0;
		for (fi=0; fi<6; fi++) {
			char *c; int wi=0;
			for (c=flds[fi]; *c && wi<elim[fi]; c++) {
				if (*c=='"') { memcpy(outs[fi]+wi,"&quot;",6); wi+=6; }
				else if (*c=='<') { memcpy(outs[fi]+wi,"&lt;",4); wi+=4; }
				else if (*c=='>') { memcpy(outs[fi]+wi,"&gt;",4); wi+=4; }
				else if (*c=='&') { memcpy(outs[fi]+wi,"&amp;",5); wi+=5; }
				else outs[fi][wi++] = *c;
			}
			if (*c) etrunc = 1;
			outs[fi][wi] = 0;
		}
		if (etrunc || toolong) {
			http_send_text(sock, "<span class='miss'>Esta linha tem op&ccedil;&otilde;es demasiado longas para o editor popup -- edite-a em Settings &gt; Editor Configs (nada foi alterado)</span>");
			return;
		}

		tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok) );
		sprintf( http_buf, "<b>Edit line</b> <span class='le-x' role='button' tabindex='0' title='Close' onclick=\"leClose()\" onkeydown=\"if(event.key==='Enter'||event.key===' ')leClose()\">Close</span><br>"
			"<input type=hidden id='le_type' value='%s'><input type=hidden id='le_id' value='%d'>"
			"<input type=hidden id='le_old' value=\"%s\">"
			"<table style='width:100%%;font-size:13px'>", type, id, eold);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

		if (isserver) {
			sprintf( http_buf, "<tr><td>Protocol</td><td><select id='le_proto'>"
				"<option value='cccam'%s>CCcam</option>"
				"<option value='newcamd'%s>Newcamd</option>"
				"<option value='cs378x'%s>CS378X</option>"
				"<option value='camd35'%s>CAMD35 (UDP)</option>"
				""
				"<option value='cache'%s>Cache</option>"
				"</select></td></tr>"
				"<tr><td>Host</td><td><input id='le_host' style='width:100%%' value=\"%s\"></td></tr>"
				"<tr><td>Port</td><td><input id='le_port' style='width:80px' value='%d'></td></tr>"
				"<tr><td>User</td><td><input id='le_user' style='width:100%%' value=\"%s\"></td></tr>"
				"<tr><td>Password</td><td><input id='le_pass' style='width:100%%' value=\"%s\"></td></tr>",
				!strcmp(proto,"cccam")?" selected":"", !strcmp(proto,"newcamd")?" selected":"",
				!strcmp(proto,"cs378x")?" selected":"", !strcmp(proto,"camd35")?" selected":"",
				!strcmp(proto,"cache")?" selected":"",
				ehost, port, euser, epass);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		}
		else if (ispeer) {
			sprintf( http_buf, "<input type=hidden id='le_proto' value='peer'>"
				"<tr><td>Host</td><td><input id='le_host' style='width:100%%' value=\"%s\"></td></tr>"
				"<tr><td>Port</td><td><input id='le_port' style='width:80px' value='%d'></td></tr>",
				ehost, port);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		}
		else {
			sprintf( http_buf, "<input type=hidden id='le_proto' value='%s'>"
				"<tr><td>User</td><td><input id='le_user' style='width:100%%' value=\"%s\"></td></tr>"
				"<tr><td>Password</td><td><input id='le_pass' style='width:100%%' value=\"%s\"></td></tr>",
				proto, euser, epass);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		}

		// fix v1.70.13 (#56): DesKey so' faz sentido em Servers Newcamd -- deixa de aparecer
		// (incorretamente) em qualquer tipo de Cliente.
		sprintf( http_buf, "<tr id='lerow_key'%s><td>DesKey (14 pairs)</td><td><input id='le_key' style='width:100%%' value=\"%s\"></td></tr>",
			(isserver && !strcmp(proto,"newcamd"))?"":" style='display:none'", ekey);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

		// fix v1.70.13 (#56): checkboxes reais por tipo/protocolo em vez de texto livre.
		// data-key = chave EXATA reconhecida pelo parser (config.c); leSave() no JS recolhe
		// os data-key das caixas marcadas em '.le-bool' no save.
		if (isserver) {
			sprintf( http_buf,
				"<tr><td>Options</td><td>"
				"<label class='le-cb'><input type=checkbox class='le-bool' data-key='nocheck'%s> No Check</label> "
				"<label class='le-cb' title='Do not reject CWs from this reader for a bad checksum (null/bad/fake CWs are still rejected)'><input type=checkbox class='le-bool' data-key='nochecksum'%s> No CW checksum</label> "
				"<label class='le-cb'><input type=checkbox class='le-bool' data-key='providrewrite'%s> Provid Rewrite</label> "
				"<label class='le-cb'><input type=checkbox class='le-bool' data-key='stealth'%s> Stealth</label> "
				"<label class='le-cb'><input type=checkbox class='le-bool' data-key='arbiter'%s> Arbiter</label>"
				"</td></tr>",
				b_nocheck?" checked":"", b_nochecksum?" checked":"", b_providrewrite?" checked":"", b_stealth?" checked":"", b_arbiter?" checked":"");
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		}
#ifdef CHECK_NEXTDCW
		else if (!strcmp(type,"user")||!strcmp(type,"f")||!strcmp(type,"mg")||!strcmp(type,"cs378xc")||!strcmp(type,"camd35c")) {
			sprintf( http_buf,
				"<tr><td>Options</td><td>"
				"<label class='le-cb'><input type=checkbox class='le-bool' data-key='dcwcheck'%s> DCW Check</label>"
				"</td></tr>", b_dcwcheck?" checked":"");
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		}
#endif
		else if (ispeer) {
			sprintf( http_buf,
				"<tr><td>Options</td><td>"
				"<label class='le-cb'><input type=checkbox class='le-bool' data-key='csp'%s> CSP</label> "
				"<label class='le-cb'><input type=checkbox class='le-bool' data-key='autoadd'%s> Auto Add</label> "
				"<label class='le-cb'><input type=checkbox class='le-bool' data-key='sendreq'%s> Send Requests</label> "
				"<label class='le-cb'><input type=checkbox class='le-bool' data-key='sendrep'%s> Send Replies</label> "
				"<label class='le-cb'><input type=checkbox class='le-bool' data-key='fwd'%s> Forward</label><br>"
				"<label class='le-cb'><input type=checkbox id='le_fblock0'%s> Block requests with ONID 0</label>"
				"</td></tr>",
				b_csp?" checked":"", b_autoadd?" checked":"", b_sendreq?" checked":"", b_sendrep?" checked":"", b_fwd?" checked":"",
				b_fblock0?" checked":"");
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		}

#ifdef CACHEEX
		// fix v1.70.14: cacheex_mode (0-3) dos clientes F:/CS378X/CAMD35 como select. "Off" (0)
		// nunca escreve nada na linha; 1/2/3 escrevem "cacheex_mode=N;" (o parser le-o em hex).
		if (le_type_has_cacheex_select(type)) {
			sprintf( http_buf,
				"<tr><td>CacheEX mode</td><td><select class='le-enum' data-key='cacheex_mode'>"
				"<option value='0'%s>Off</option><option value='1'%s>1</option>"
				"<option value='2'%s>2 (receive)</option><option value='3'%s>3 (full)</option>"
				"</select></td></tr>",
				cxmode==0?" selected":"", cxmode==1?" selected":"", cxmode==2?" selected":"", cxmode==3?" selected":"");
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		}
#endif

		// fix v1.70.13 (#56): campo livre so' para as restantes opcoes nao-booleanas. Para os
		// tipos "inseguros" (Servers, clientes CS378X/CAMD35, Cache Peer) o save valida cada
		// chave aqui escrita contra a whitelist antes de gravar (le_freetext_is_valid).
		sprintf( http_buf, "<tr><td>Outras op&ccedil;&otilde;es</td><td><input id='le_opts' style='width:100%%' value=\"%s\" placeholder='%s'></td></tr>"
			"<tr><td></td><td style='text-align:right'><button class='sbutton' onclick=\"leSave()\">Save line</button> <button class='sbutton' onclick=\"leClose()\">Cancel</button></td></tr>"
			"</table>"
			"<script>"
			"var lep=document.getElementById('le_proto');"
			"function leProtoChange(){var k=document.getElementById('lerow_key');var p=document.getElementById('le_proto').value;if(k)k.style.display=(p=='newcamd')?'':'none';}"
			"if(lep&&lep.tagName==='SELECT'){lep.onchange=leProtoChange;}"
			"</script>",
			eopts,
			isserver?"e.g. hop=3; profiles=15003; budget_max=60":
			ispeer?"e.g. shares=1,0100:000000:0000":
			(!strcmp(type,"cs378xc")||!strcmp(type,"camd35c"))?"e.g. profiles=15003":
			"e.g. profiles=15003; name=John");
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_flush(&tcpbuf, sock);
		return;
	}

	if (!strcmp(str_action, "save")) {
		// fix v1.70.14: parametros lidos por le_param (corpo POST sem os limites do parser de GET).
		char b_old[400], b_proto[32], b_host[200], b_port[16], b_user[120], b_pass[120], b_key[120];
		char b_opts[4200], b_bool[420], b_enum[420], b_fb0[8], b_end[8];
		int lebad = 0, r_;
#define LEP(var,name,buf) char *var = NULL; r_ = le_param(req, name, buf, (int)sizeof(buf)); if (r_ < 0) lebad = 1; else if (r_ > 0) var = buf;
		LEP(g, "old", b_old)
		LEP(p_proto, "proto", b_proto)
		LEP(p_host, "host", b_host)
		LEP(p_port, "port", b_port)
		LEP(p_user, "user", b_user)
		LEP(p_pass, "pass", b_pass)
		LEP(p_key, "key", b_key)
		LEP(p_opts, "opts", b_opts)
		LEP(p_bool, "bool", b_bool) // CSV das checkboxes '.le-bool' marcadas
		LEP(p_fblock0, "fblock0", b_fb0) // Cache Peer -- "1"/"0"
		LEP(p_enum, "enum", b_enum) // selects do popup, "k1:v1,k2:v2" (ex: cacheex_mode:2)
		LEP(p_end, "end", b_end)
#undef LEP
		if (lebad) { http_send_text(sock, "<span class='miss'>Campo demasiado longo -- nada foi gravado</span>"); return; }
		// marcador final: se faltar, o pedido chegou truncado (ou e' de uma versao antiga da pagina) --
		// recusa em vez de gravar opcoes/checkboxes incompletas.
		if (!p_end || strcmp(p_end,"1")) { http_send_text(sock, "<span class='miss'>Pedido incompleto -- nada foi gravado (recarregue a p&aacute;gina com Ctrl+F5)</span>"); return; }
		char host[128], user[64], pass[64], key[64], opts[2048], old[256]; // fix v1.70.14: opts era 640
		host[0]=user[0]=pass[0]=key[0]=opts[0]=old[0]=0;
		// fix v1.70.14: base64_pdecode nao tem limite de destino -- recusa antes de decodificar
		// (antes um campo > 639 bytes dava overflow de stack).
		if (p_opts && strlen(p_opts) > 2600) { http_send_text(sock, "<span class='miss'>Campo 'Outras op&ccedil;&otilde;es' demasiado longo -- nada foi gravado</span>"); return; }
		if ((p_host && strlen(p_host)>170) || (p_user && strlen(p_user)>85) || (p_pass && strlen(p_pass)>85) || (p_key && strlen(p_key)>85) || (g && strlen(g)>340)) { http_send_text(sock, "<span class='miss'>Campo demasiado longo -- nada foi gravado</span>"); return; }
		if (p_host && *p_host) base64_pdecode(p_host, host);
		if (p_user && *p_user) base64_pdecode(p_user, user);
		if (p_pass && *p_pass) base64_pdecode(p_pass, pass);
		if (p_key && *p_key) base64_pdecode(p_key, key);
		if (p_opts && *p_opts) base64_pdecode(p_opts, opts);
		if (g && *g) base64_pdecode(g, old);
		int port = p_port ? atoi(p_port) : 0;
		const char *proto = p_proto ? p_proto : "cccam";
		int isserver = !strcmp(type,"server");
		int ispeer = !strcmp(type,"peer");

		// fix v1.70.13 (#56): lista CSV (',k1,k2,...,') das checkboxes marcadas no browser.
		char boolcsv[400]; boolcsv[0]=0;
		if (p_bool && *p_bool) {
			boolcsv[0]=',';
			strncpy(boolcsv+1, p_bool, sizeof(boolcsv)-3);
			boolcsv[sizeof(boolcsv)-2] = 0;
			strcat(boolcsv, ",");
		}

		// fix v1.70.13 (#56): campo livre -- para tipos "inseguros" (sem fallback no parser)
		// e' validado por whitelist: se aparecer QUALQUER chave desconhecida, REJEITA TODA a
		// gravacao (nada e' escrito) para nunca corromper o parse do resto do ficheiro. Para
		// os restantes tipos (parser com fallback seguro) mantem-se livre, como antes.
		// fix v1.70.14: nos clientes, dcwcheck (checkbox) e cacheex_mode (select) NUNCA vem do campo
		// livre -- se la estiverem (ex: texto antigo colado) sao descartados aqui, para nao
		// duplicar a chave nem contrariar o controlo.
		if (!isserver && !ispeer) {
			char tmpo[2100];
			le_blk_filter(opts, "dcwcheck", "cacheex_mode", tmpo, sizeof(tmpo), NULL, 0, NULL, 0);
			snprintf(opts, sizeof(opts), "%s", tmpo);
		}
		char freetext[2100]; freetext[0] = 0;
		if (le_type_is_unsafe(type)) {
			char badkey[64];
			if (!le_validate_freetext(type, opts, freetext, sizeof(freetext), badkey, sizeof(badkey))) {
				char msg[200];
				snprintf(msg, sizeof(msg), "<span class='miss'>Op&ccedil;&atilde;o desconhecida '%s' em \"Outras op&ccedil;&otilde;es\" -- nada foi gravado para n&atilde;o corromper o ficheiro</span>", badkey);
				http_send_text(sock, msg);
				return;
			}
		}
		else {
			char *t = opts;
			while (*t==' '||*t=='\t') t++;
			if (*t) {
				if (t[0]=='{') t++;
				int l = (int)strlen(t);
				if (l && t[l-1]=='}') t[l-1]=0;
				snprintf(freetext, sizeof(freetext), "%s", t);
			}
		}

		// fix v1.70.13 (#56): tail = checkboxes marcadas (so' as validas p/ este tipo) +
		// campo livre (ja' validado acima). Uma checkbox desmarcada NUNCA e' escrita -- nunca
		// fica "key=no;" nem comentada, simplesmente nao aparece no texto gravado.
		char tail[2400]; tail[0] = 0;
		{
			char opttxt[2300]; int ol = 0;
			opttxt[0] = 0;
			if (ispeer) {
				if (le_bool_checked(boolcsv,"csp")) ol += sprintf(opttxt+ol,"csp=yes; ");
				if (le_bool_checked(boolcsv,"autoadd")) ol += sprintf(opttxt+ol,"autoadd=yes; ");
				if (le_bool_checked(boolcsv,"sendreq")) ol += sprintf(opttxt+ol,"sendreq=yes; ");
				if (le_bool_checked(boolcsv,"sendrep")) ol += sprintf(opttxt+ol,"sendrep=yes; ");
				if (le_bool_checked(boolcsv,"fwd")) ol += sprintf(opttxt+ol,"fwd=yes; ");
			}
			else if (isserver) {
				if (le_bool_checked(boolcsv,"nocheck")) ol += sprintf(opttxt+ol,"nocheck=yes; ");
				if (le_bool_checked(boolcsv,"nochecksum")) ol += sprintf(opttxt+ol,"nochecksum=yes; ");
				if (le_bool_checked(boolcsv,"providrewrite")) ol += sprintf(opttxt+ol,"providrewrite=yes; ");
				if (le_bool_checked(boolcsv,"stealth")) ol += sprintf(opttxt+ol,"stealth=yes; ");
				if (le_bool_checked(boolcsv,"arbiter")) ol += sprintf(opttxt+ol,"arbiter=yes; ");
			}
			else {
				// fix v1.70.14: clientes. cacheex_mode (select): 0/ausente nao escreve nada.
				// dcwcheck (checkbox): so' se escreve quando DIFERE do valor global por omissao do
				// protocolo -- "yes" se ligado e o global e' off, "no" se desligado e o global e' on
				// (F:/MG:/USER: herdam o global, por omissao ON; sem "no" desmarcar nao teria efeito).
				// Igual ao global = nada escrito (a linha fica sem a chave, como o utilizador pediu).
				if (le_type_has_cacheex_select(type)) {
					int cxv = le_enum_get(p_enum, "cacheex_mode");
					if (cxv>=1 && cxv<=3) ol += sprintf(opttxt+ol,"cacheex_mode=%d; ", cxv);
				}
#ifdef CHECK_NEXTDCW
				if (le_bool_is_valid(type,"dcwcheck")) {
					int want = le_bool_checked(boolcsv,"dcwcheck")?1:0;
					if (want != le_dcwcheck_default(type)) ol += sprintf(opttxt+ol,"dcwcheck=%s; ", want?"yes":"no");
				}
#endif
			}
			if (freetext[0]) ol += snprintf(opttxt+ol, sizeof(opttxt)-ol, "%s", freetext);
			if (ol>0) {
				while (ol>0 && opttxt[ol-1]==' ') ol--; // apara espaco a mais antes do "}"
				opttxt[ol] = 0;
				snprintf(tail, sizeof(tail), " { %s }", opttxt);
			}
		}

		char newline[4096]; // fix v1.70.14: era 1024
		newline[0] = 0;
		if (isserver) {
			if (!strcmp(proto,"newcamd")) sprintf(newline, "N: %s %d %s %s %s%s", host, port, user, pass, key, tail);
			else if (!strcmp(proto,"cccam")) sprintf(newline, "C: %s %d %s %s%s", host, port, user, pass, tail);
			else if (!strcmp(proto,"cs378x")) sprintf(newline, "CS378X SERVER: %s %d %s %s%s", host, port, user, pass, tail);
			else if (!strcmp(proto,"camd35")) sprintf(newline, "CAMD35 SERVER: %s %d %s %s%s", host, port, user, pass, tail);

			else if (!strcmp(proto,"cache")) sprintf(newline, "CACHE: %s %d %s %s", host, port, user, pass);
			else sprintf(newline, "C: %s %d %s %s%s", host, port, user, pass, tail);
			if (old[0] && host[0]) config_line_replace("Servers.cfg", old, newline);
		}
		else if (ispeer) {
			// fix v1.70.13 (#56): formato real confirmado no parser (config.c):
			// CACHE PEER: host porta [0|1] [ { opcoes } ] -- o 0|1 (fblock0onid) e'
			// posicional, nunca uma chave dentro de "{ }".
			int fblock0 = (p_fblock0 && !strcmp(p_fblock0,"1")) ? 1 : 0;
			sprintf(newline, "CACHE PEER: %s %d %d%s", host, port, fblock0, tail);
			if (old[0] && host[0]) config_line_replace("Cache.cfg", old, newline);
		}
		else {
			// fix v1.70.14: (1) o tipo de linha vem do 'type' (nunca do 'proto' enviado pelo
			// browser -- era "user" para MG/CS378X/CAMD35 e a linha virava "USER:"); (2) o texto
			// posicional da linha original (numero de reshare das F-lines, "F: u p 2 {..}") e'
			// lido do ficheiro e preservado.
			char kw[24];
			if (!strcmp(type,"f")) strcpy(kw,"F:");
			else if (!strcmp(type,"mg")) strcpy(kw,"MG:");
			else if (!strcmp(type,"cs378xc")) strcpy(kw,"CS378X USER:");
			else if (!strcmp(type,"camd35c")) strcpy(kw,"CAMD35 USER:");
			else strcpy(kw,"USER:");
			char rawline[4096], rpos[200], rblk[2300];
			rpos[0] = 0;
			if (old[0] && cfg_read_matching_line(old, rawline, sizeof(rawline)))
				le_split_client_line(rawline, rpos, sizeof(rpos), rblk, sizeof(rblk));
			sprintf(newline, "%s %s %s%s%s%s", kw, user, pass, rpos[0]?" ":"", rpos, tail);
			if (old[0]) config_line_replace("Clients.cfg", old, newline);
		}
		if (!newline[0]) { http_send_text(sock, "<span class='miss'>ERROR</span>"); return; }

		// reload
		free_filenames( &cfg );
		reread_config( &cfg );
		check_config( &cfg );
		cfg_set_id_counters( &cfg );
		lite_load();
		ipblock_load();
		http_send_text(sock, "<span class='success'>OK</span>");
		return;
	}

	http_send_text(sock, "?");
}

// v1.51: tabela de Packages (definida junto do http_send_packages; usada na pagina de Profiles)
void http_send_packages_table(struct tcp_buffer_data *tcpbuf, int sock);


// ja renderizado na tabela de profiles?
static int profile_is_rendered(int *rendered, int nrendered, int id)
{
	int k;
	for (k=0; k<nrendered; k++) if (rendered[k]==id) return 1;
	return 0;
}

// decode %XX e '+' num string de query
void urldecode(char *dst, const char *src, int max)
{
	int i = 0;
	while (*src && i<max-1) {
		if (*src=='%' && src[1] && src[2]) {
			char h[3] = { src[1], src[2], 0 };
			dst[i++] = (char)strtol(h, NULL, 16);
			src += 3;
		}
		else if (*src=='+') { dst[i++] = ' '; src++; }
		else dst[i++] = *src++;
	}
	dst[i] = 0;
}


void http_send_profiles(int sock, http_request *req)
{
	char http_buf[2048];
	struct tcp_buffer_data tcpbuf;
	char cell[13][8192];

	//  Get Params
	char *str_action = isset_get( req, "action");
	int get_action = 0;
	if (str_action) {
		if (!strcmp(str_action,"div")) get_action = ACTION_DIV;
		else if (!strcmp(str_action,"row")) get_action = ACTION_ROW;
		else if (!strcmp(str_action,"onprof")) get_action = ACTION_ENABLE; // descomentar perfil por nome
		else if (!strcmp(str_action,"xml")) get_action = ACTION_XML; // Get Clients info in xml
		else str_action = NULL;
	}
	if (get_action==ACTION_ENABLE) {
		char *pname = isset_get( req, "name");
		if (pname && pname[0]) {
			char namebuf[128];
			urldecode(namebuf, pname, sizeof(namebuf));
			profile_config_toggle(namebuf, 1);
		}
		http_send_ok(sock);
		return;
	}
	if (!str_action) { str_action = "page"; get_action = ACTION_PAGE; }
	//
	if (get_action==ACTION_XML) {
		char *str_id = isset_get( req, "id"); // CCcam server ID
		int get_id = 0;
		if (str_id) get_id = atoi( str_id );
		struct cardserver_data *cs = getcsbyid( get_id );

		tcp_init(&tcpbuf);
		tcp_writestr(&tcpbuf, sock, "HTTP/1.1 200 OK\r\nAccept-Ranges: bytes\r\nCache-Control: no-cache, no-store, must-revalidate\r\nConnection: close\r\nContent-Type: application/xml\r\n\r\n");
		tcp_writestr(&tcpbuf, sock, "<multics>");
		struct cardserver_data *srv;
		if (cs) srv = cs; else srv = cfg.cardserver;
		while (srv) {
			tcp_writestr(&tcpbuf, sock, "\n<profile>");
			sprintf(http_buf, "<id>%d</id>", srv->id); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			sprintf(http_buf, "<name>%s</name>", srv->name); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			sprintf(http_buf, "<caid>%04x</caid>", srv->card.caid); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			int i;
			for (i=0; i<srv->card.nbprov; i++) {
				sprintf(http_buf, "<provider>%06x</provider>", srv->card.prov[i].id);
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
			sprintf(http_buf, "<totalecm>%d</totalecm>", srv->ecmaccepted+srv->ecmdenied); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			sprintf(http_buf, "<acceptedecm>%d</acceptedecm>", srv->ecmaccepted); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			sprintf(http_buf, "<ecmok>%d</ecmok>", srv->ecmok); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			tcp_writestr(&tcpbuf, sock, "\n</profile>");
			if (cs) break; else srv = srv->next;
		}
		tcp_writestr(&tcpbuf, sock, "\n</multics>");
		tcp_flush(&tcpbuf, sock);
		return;
	}
	//
	int i;
	char *id = isset_get( req, "id");
	// Get Peer ID
	if (id)	{
		i = atoi(id);
		//look for server
		struct cardserver_data *cs = cfg.cardserver;
		while (cs) {
			if (cs->id==(uint32_t)i) break;
			cs = cs->next;
		}
		if (!cs) return;
		// Send XML CELLS
		getprofilecells(cs,cell);
		for(i=0; i<11; i++) xmlescape( cell[i] );
		char buf[22000] = "";
		snprintf( buf, sizeof(buf), "<profile>\n<c0>%s</c0>\n<c1_c>%s</c1_c>\n<c1>%s</c1>\n<c2>%s</c2>\n<c3>%s</c3>\n<c4>%s</c4>\n<c5>%s</c5>\n<c6>%s</c6>\n<c7>%s</c7>\n<c8>%s</c8>\n<c9>%s</c9>\n</profile>\n",cell[0],cell[10],cell[1],cell[2],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9] );
		http_send_xml( sock, req, buf, strlen(buf));
		return;
	}


	tcp_init(&tcpbuf);

	tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok) ); // header tambem no div (XHR exige status line)
	if (get_action==ACTION_PAGE) {
		tcp_write(&tcpbuf, sock, http_html, strlen(http_html) );
		tcp_write(&tcpbuf, sock, http_head, strlen(http_head) );
		sprintf( http_buf, html_title, cfg.http.title, "Profiles"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_write(&tcpbuf, sock, http_link, strlen(http_link) );
		tcp_write(&tcpbuf, sock, http_style, strlen(http_style) );
		// JS
		tcp_write(&tcpbuf, sock, http_javascript, strlen(http_javascript) );
        tcp_writestr(&tcpbuf, sock, "\n<script type='text/javascript'>");
		// ACTIONS REQUEST
		tcp_writestr(&tcpbuf, sock, "\nfunction imgrequest( url, el )\n{\n	var httpRequest;\n	try { httpRequest = new XMLHttpRequest(); }\n	catch (trymicrosoft) { try { httpRequest = new ActiveXObject('Msxml2.XMLHTTP'); } catch (oldermicrosoft) { try { httpRequest = new ActiveXObject('Microsoft.XMLHTTP'); } catch(failed) { httpRequest = false; } } }\n	if (!httpRequest) { alert('Your browser does not support Ajax.'); return false; }\n	if ( typeof(el)!='undefined' ) {\n		el.onclick = null;\n		el.style.opacity = '0.7';\n		httpRequest.onreadystatechange = function()\n		{\n			if (httpRequest.readyState == 4) if (httpRequest.status == 200) el.style.opacity = '0.3';\n		}\n	}\n	httpRequest.open('GET', url, true);\n	httpRequest.send(null);\n}\n");
		// UPD ROW
		tcp_writestr(&tcpbuf, sock, "\nfunction xmlupdateRow( xmlDoc, id )\n{\n	var row = document.getElementById(id);\n	row.cells.item(0).innerHTML = xmlDoc.getElementsByTagName('c0')[0].childNodes[0].nodeValue;\n	row.cells.item(1).className = xmlDoc.getElementsByTagName('c1_c')[0].childNodes[0].nodeValue;\n	row.cells.item(1).innerHTML = xmlDoc.getElementsByTagName('c1')[0].childNodes[0].nodeValue;\n	row.cells.item(2).innerHTML = xmlDoc.getElementsByTagName('c2')[0].childNodes[0].nodeValue;\n	row.cells.item(3).innerHTML = xmlDoc.getElementsByTagName('c3')[0].childNodes[0].nodeValue;\n	row.cells.item(4).innerHTML = xmlDoc.getElementsByTagName('c4')[0].childNodes[0].nodeValue;\n	row.cells.item(5).innerHTML = xmlDoc.getElementsByTagName('c5')[0].childNodes[0].nodeValue;\n	row.cells.item(6).innerHTML = xmlDoc.getElementsByTagName('c6')[0].childNodes[0].nodeValue;\n	row.cells.item(7).innerHTML = xmlDoc.getElementsByTagName('c7')[0].childNodes[0].nodeValue;\n	row.cells.item(8).innerHTML = xmlDoc.getElementsByTagName('c8')[0].childNodes[0].nodeValue;\n	row.cells.item(9).innerHTML = xmlDoc.getElementsByTagName('c9')[0].childNodes[0].nodeValue;\n}\n");
		char url[256];
		sprintf( url, "'/profiles?id='+idx");
		sprintf( http_buf, HTTP_UPDATE_ROW, url);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		// UPD DIV
		sprintf( url, "/profiles?action=div");
		sprintf( http_buf, HTTP_UPDATE_DIV, cfg.http.autorefresh*1000, url);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		//
		tcp_writestr(&tcpbuf, sock, "\nfunction start()\n{\n	setautorefresh(autorefresh);\n}");
		tcp_writestr(&tcpbuf, sock, "\n</script>\n");
		//
		tcp_write(&tcpbuf, sock, http_head_, strlen(http_head_) );
		tcp_writestr(&tcpbuf, sock, "\n<body onload=\"start();\">");
		tcp_write_menu(&tcpbuf, sock,PAGE_PROFILES);
		// DIV
		tcp_writestr(&tcpbuf, sock, "<div id='mainDiv'>");
	}

	tcp_writestr(&tcpbuf, sock, "<br>\n<table class=maintable width=100%%><tr><th width=150px>Profile name</th><th width=50px>Port</th><th width=60px>EcmTime</th><th width=60px>TotalECM</th><th width=90px>AcceptedECM</th><th width=80px>Ecm OK</th><th width=85px>Cache/Ex Hits</th><th width=80px>Instant Hits</th><th width=80px>Clients</th><th width=56px>Caid</th><th>Ident Provider</th><th width=90px>Actions</th></tr>");

	int alt=0;
	int rendered[128];
	int nrendered = 0;

	// 1) perfis por ordem do profiles.cfg (ativos normais + comentados com ON)
	{
		char *fname = NULL;
		struct filename_data *fsx = cfg.files;
		while (fsx) {
			if (strstr(fsx->name,"profiles.cfg")) { fname = fsx->name; break; }
			fsx = fsx->next;
		}
		if (fname) {
			pthread_mutex_lock(&pfile_mutex);
			FILE *fp = fopen(fname, "r");
			if (fp) {
				int sz = (int)fread(pfilebuf, 1, PFILE_MAX, fp);
				fclose(fp);
				if ((sz>0)&&(sz<PFILE_MAX)) {
					pfilebuf[sz] = 0;
					char *p = pfilebuf;
					while (*p) {
						char *start = p;
						while (*p && *p!='\n') p++;
						int hasnl = (*p=='\n');
						char *eol = p;
						if (*p) p++;
						*eol = 0;
						char *q = start;
						while (*q==' '||*q=='\t') q++;
						int commented = 0;
						if (*q=='#') { commented = 1; q++; while (*q==' '||*q=='\t') q++; }
						if (*q=='[') {
							char secname[128] = "";
							char *a = q+1;
							int n = 0;
							while (*a && *a!=']' && n<120) secname[n++] = *a++;
							secname[n] = 0;
							if (secname[0]) {
								// perfis internos (DEFAULT/BISS Emu) nao aparecem na lista
								if (!strcmp(secname,"DEFAULT") || !strcmp(secname,"BISS Emu")) {
									struct cardserver_data *w2 = cfg.cardserver;
									while (w2) {
										if (!strcmp(w2->name, secname)) { if (nrendered<128) rendered[nrendered++] = w2->id; break; }
										w2 = w2->next;
									}
								}
								else {
								struct cardserver_data *fcs = NULL;
								struct cardserver_data *walk = cfg.cardserver;
								while (walk) {
									if (!profile_is_rendered(rendered, nrendered, walk->id) && !strcmp(walk->name, secname)) { fcs = walk; break; }
									walk = walk->next;
								}
								if (fcs) {
									if (alt==1) alt=2; else alt=1;
									getprofilecells( fcs, cell );
									snprintf( http_buf, sizeof(http_buf),"\n<tr id=\"Row%d\" class=alt%d onMouseOver='setupdateRow(%d)' onMouseOut='setupdateRow(0)'><td>%s</td><td class=%s>%s</td><td align=center>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td></tr>",fcs->id,alt,fcs->id,cell[0],cell[10],cell[1],cell[2],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[11],cell[12]);
									tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
									if (nrendered<128) rendered[nrendered++] = fcs->id;
								}
								else if (commented) {
									char encname[160];
									int a = 0, b = 0;
									while (secname[b] && a<155) {
										if (secname[b]==' ') { encname[a++]='%'; encname[a++]='2'; encname[a++]='0'; }
										else encname[a++] = secname[b];
										b++;
									}
									encname[a] = 0;
									if (alt==1) alt=2; else alt=1;
									snprintf( http_buf, sizeof(http_buf),"\n<tr class=alt%d><td>%s (commented out)</td><td align=center>-</td><td align=center>-</td><td align=center>-</td><td align=center>-</td><td align=center>-</td><td align=center>-</td><td align=center>-</td><td align=center>-</td><td align=center>-</td><td>-</td><td><span style='float:right;'><span class='icobtn on' title='Enable (removes the # in profiles.cfg)' onclick=\"imgrequest('/profiles?action=onprof&name=%s',this);setTimeout('updateDiv()',3000);setTimeout('updateDiv()',6000);setTimeout('updateDiv()',9000)\">ON</span></span></td></tr>", alt, secname, encname);
									tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
								}
								} // fim do else (skip DEFAULT/BISS Emu)
							}
						}
						if (hasnl) *eol = '\n';
					}
				}
			}
			pthread_mutex_unlock(&pfile_mutex);
		}
	}

	// 2) perfis ativos que nao estao no profiles.cfg
	struct cardserver_data *cs = cfg.cardserver;
	while(cs) {
		if ( strcmp(cs->name,"DEFAULT") && strcmp(cs->name,"BISS Emu") && !profile_is_rendered(rendered, nrendered, cs->id)) {
			if (alt==1) alt=2; else alt=1;
			getprofilecells( cs, cell );
			snprintf( http_buf, sizeof(http_buf),"\n<tr id=\"Row%d\" class=alt%d onMouseOver='setupdateRow(%d)' onMouseOut='setupdateRow(0)'><td>%s</td><td class=%s>%s</td><td align=center>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td></tr>",cs->id,alt,cs->id,cell[0],cell[10],cell[1],cell[2],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[11],cell[12]);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		}
		cs = cs->next;
	}
	// Total
	if (alt==1) alt=2; else alt=1;
	int totecm = 0;
	int totecmaccepted = 0;
	int totecmok = 0;
	int totcachehits = 0;
	int totcacheihits = 0;
	cs = cfg.cardserver;
	while(cs) {
		totecm += cs->ecmaccepted+cs->ecmdenied;
		totecmaccepted += cs->ecmaccepted;
		totecmok += cs->ecmok;
		totcachehits += cs->hits.csp;
#ifdef CACHEEX
		totcachehits += cs->hits.cacheex;
#endif
		totcacheihits += cs->hits.instant.csp;
#ifdef CACHEEX
		totcacheihits += cs->hits.instant.cacheex;
#endif
		cs = cs->next;
	}
	snprintf( http_buf, sizeof(http_buf),"\n<tr class=alt3><td align=right>Total (%d)</td><td align=center>-</td><td align=center>-</td>",total_profiles()); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	sprintf( http_buf,"<td align=center>%d</td>",totecm); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	tcp_writeecmdata(&tcpbuf, sock, totecmaccepted, totecm);
	tcp_writeecmdata(&tcpbuf, sock, totecmok, totecmaccepted);
	tcp_writeecmdata(&tcpbuf, sock, totcachehits, totecmok);
	tcp_writeecmdata(&tcpbuf, sock, totcacheihits, totcachehits);
	sprintf( http_buf, "<td align=center>-</td><td align=center>-</td><td align=center>-</td><td></td></tr>"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	// Speed
	uint32_t ticks = GetTickCount()/1000;
	snprintf( http_buf, sizeof(http_buf),"<tr class=alt2><td align=right>Average speed</td><td colspan=2 align=center>(per minute)</td>"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	sprintf( http_buf,"<td align=center>%d</td>", totecm*60/ticks); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	sprintf( http_buf,"<td>%d</td>", totecmaccepted*60/ticks); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	sprintf( http_buf,"<td>%d</td>", totecmok*60/ticks); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	sprintf( http_buf,"<td>%d</td>", totcachehits*60/ticks); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	sprintf( http_buf,"<td>%d</td>", totcacheihits*60/ticks); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	sprintf( http_buf, "<td align=center>-</td><td align=center>-</td><td align=center>-</td><td></td></tr>"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

	sprintf( http_buf, "\n</table>"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

	// v1.51: a tabela de Packages fundiu-se na pagina de Profiles
	http_send_packages_table(&tcpbuf, sock);

	if (get_action==ACTION_PAGE) {
		tcp_writestr(&tcpbuf, sock, "\n</div></body></html>");
	}
	tcp_flush(&tcpbuf, sock);
}

///////////////////////////////////////////////////////////////////////////////
// PROFILE
///////////////////////////////////////////////////////////////////////////////

void cs_clients( struct cardserver_data *cs, int *total, int *connected, int *active )
{
	*total = 0;
	*connected = 0;
	*active = 0;
	struct cs_client_data *cli=cs->newcamd.client;
	while (cli) {
		(*total)++;
		if (cli->connection.status>0) {
			(*connected)++;
			if ( (GetTickCount()-cli->lastecmtime) < 20000 ) (*active)++;
		}
		cli=cli->next;
	}
}

void cs_allclients( int *total, int *connected, int *active )
{
	*total = 0;
	*connected = 0;
	*active = 0;

	struct cardserver_data *cs = cfg.cardserver;
	while (cs) {
		struct cs_client_data *cli = cs->newcamd.client;
		while (cli) {
			(*total)++;
			if (cli->connection.status>0) {
				(*connected)++;
				if ( (GetTickCount()-cli->lastecmtime) < 20000 ) (*active)++;
			}
			cli=cli->next;
		}
		cs = cs->next;
	}
}


char *programid(unsigned int id)
{
	typedef struct {
		char name[13];
		unsigned int id;
	} tnewcamdprog; 

	static tnewcamdprog camdp[] = { 
		{ "Generic", 0x0000 },
		{ "VDRSC",   0x5644 },
		{ "LCE", 0x4C43 },
		{ "Camd3", 0x4333 },
		{ "Gbox2CS", 0x6762 },
		{ "Mgcamd", 0x6D67 },
		{ "WinCSC", 0x7763 },
		{ "newcs", 0x6E73 },
		{ "cx", 0x6378 },
		{ "Kaffeine", 0x6B61 },
		{ "Evocamd", 0x6576 },
		{ "CCcam", 0x4343 },
		{ "Tecview", 0x5456 },
		{ "AlexCS", 0x414C },
		{ "Rqcamd", 0x0666 },
		{ "Rq-echo", 0x0667 },
		{ "Acamd", 0x9911 },
		{ "Cardlink", 0x434C },
		{ "Octagon", 0x4765 },
		{ "sbcl", 0x5342 },
		{ "NextYE2k", 0x6E65 },
		{ "NextYE2k", 0x4E58 },
		{ "DiabloCam/UW", 0x4453 },
		{ "OScam", 0x8888 },
		{ "Scam", 0x7363 },
		{ "Rq-sssp/CW", 0x0669 },
		{ "Rq-sssp/CS", 0x0665 },
		{ "JlsRq", 0x0769 },
		{ "eyetvCamd", 0x4543 }
	};
	static char unknown[] = "Unknown";
	unsigned int i;
	id = id & 0xffff;
	for( i=0; i<sizeof(camdp)/sizeof(tnewcamdprog); i++ )
		if (camdp[i].id==id) return camdp[i].name;
	return unknown;
}



///////////////////////////////////////////////////////////////////////////////

void getnewcamdclientcells(struct cs_client_data *cli, char cell[13][2048])
{
	char temp[2048];
	unsigned int ticks = GetTickCount();
	unsigned int d;
	int i;
	for (i=0; i<13; i++) cell[i][0] = 0;
	// [0] CLIENT: user + ponto de estado
	{
		const char *dotc = "o";
		if (cli->connection.status>0) {
			int eac = cli->ecmnb-cli->ecmdenied;
			int n = eac ? (cli->ecmok*100)/eac : 0;
			dotc = n>=90 ? "g" : (n>=60 ? "a" : "r");
		}
		else if (cli->flags&FLAG_DISABLE) dotc = "r";
		sprintf( cell[0],"<span class='dot %s'></span><a href='/newcamdclient?id=%d'>%s</a>", dotc, cli->id, cli->realname?cli->realname:cli->user);
	}
	// [1] PROTOCOLO (real: protocolo + software detectado da box)
	if (cli->connection.status>0)
		http_client_proto(cli, cell[1], 2048);
	else
		strcpy( cell[1], " ");
	// [2] IP
	if (cli->connection.status>0) {
		char *p = getcountrycodebyip(cli->ip);
		if (p) sprintf( cell[2],"<img src='/flag_%s.gif' title='%s'> %s", p, getcountryname(p), (char*)ip2string(cli->ip) ); else sprintf( cell[2], "%s", (char*)ip2string(cli->ip) );
	}
	else
		strcpy( cell[2], " ");
	// [3] CONNECTED (duracao compacta + expire) / [12] estado
	if (cli->connection.status>0) {
		d = (ticks-cli->connection.time)/1000;
		if (cli->ecm.busy) strcpy( cell[12], "busy"); else strcpy( cell[12], "online");
		http_age_str(d, cell[3], 2048);
	}
	else {
		strcpy( cell[12], "offline");
		if (cli->flags&FLAG_DELETE) sprintf( cell[3],"Removed");
		else if (cli->flags&FLAG_EXPIRED) sprintf( cell[3],"Expired");
		else if (cli->flags&FLAG_DISABLE) sprintf( cell[3],"Disabled");
		else sprintf( cell[3],"offline");
	}
#ifdef EXPIREDATE
	if (cli->enddate.tm_year) {
		sprintf( temp,"<br><span class='muted'>Expire: %d-%02d-%02d</span>", 1900+cli->enddate.tm_year, cli->enddate.tm_mon+1, cli->enddate.tm_mday);
		strcat( cell[3], temp );
	}
#endif
	// [4] LOGINS (com o detalhe no tooltip)
	sprintf( cell[4], "<span title='Successful: %d | Aborted: %d | Total Zap: %d | Freeze: %d'>%d</span>", cli->nblogin, cli->nbloginerror, cli->zap, cli->freeze, cli->nblogin );
	// [5] ECM TOTAL
#ifdef SRV_CSCACHE
	if (cli->cachedcw) sprintf( cell[5], "%d [%d]", cli->ecmnb, cli->cachedcw); else sprintf( cell[5], "%d", cli->ecmnb );
#else
	sprintf( cell[5], "%d", cli->ecmnb );
#endif
	// [6] ECM ACCEPTED (barra) / [7] ECM OK (barra)
	int ecmaccepted = cli->ecmnb-cli->ecmdenied;
	getstatcell( ecmaccepted, cli->ecmnb, cell[6]);
	getstatcell( cli->ecmok, ecmaccepted, cell[7]);
	// [8] ECM TIME
	if (cli->ecmok)
		sprintf( cell[8],"%d ms",(cli->ecmoktime/cli->ecmok) );
	else
		sprintf( cell[8],"-- ms");
	// [9] CHANNEL NAME + [10] CAID:IDENT (v1.51: separados)
	if (cli->connection.status<=0 && cli->connection.lastseen) {
		d = (ticks-cli->connection.lastseen)/1000;
		http_age_str(d, temp, sizeof(temp)); sprintf( cell[9], "Last Seen %s", temp);
		strcpy( cell[10], " ");
	}
	else if ( cli->lastecm.caid ) {
		if (cli->lastecm.status) sprintf( cell[9],"<span class=success>%s</span>", getchname(cli->lastecm.caid, cli->lastecm.prov, cli->lastecm.sid));
		else sprintf( cell[9],"<span class=failed>%s</span>", getchname(cli->lastecm.caid, cli->lastecm.prov, cli->lastecm.sid));
		sprintf( cell[10], "<span class='muted'>%04x:%06x:%04x</span>", cli->lastecm.caid, cli->lastecm.prov, cli->lastecm.sid );
	}
	else { strcpy( cell[9], " "); strcpy( cell[10], " "); }
	// [11] ACTIONS (ON/OFF + DEL)
	strcpy( cell[11], "<span style='display:inline-flex;gap:2px;white-space:nowrap;'>");
	if ( !(cli->flags&(FLAG_DELETE|FLAG_EXPIRED)) ) {
		if (cli->flags&FLAG_DISABLE) {
			sprintf( temp," <span class='icobtn on' title='Enable' onclick=\"imgrequest('/newcamdclient?id=%d&action=enable',this);setTimeout('updateDiv()',600)\">ON</span>",cli->id);
			strcat( cell[11], temp );
		}
		else {
			sprintf( temp," <span class='icobtn off' title='Disable' onclick=\"imgrequest('/newcamdclient?id=%d&action=disable',this);setTimeout('updateDiv()',600)\">OFF</span>",cli->id);
			strcat( cell[11], temp );
		}
	}
	sprintf( temp," <span class='icobtn del' title='Delete this entry from the config file' onclick=\"if(confirm('Delete user %s from the config file?')) imgrequest('/newcamdclient?id=%d&action=delete',this);setTimeout('updateDiv()',900)\">DEL</span>",cli->user,cli->id);
	strcat( cell[11], temp );
	sprintf( temp," <span class='icobtn ed' title='Edit line (popup)' onclick=\"leOpen('user',%d)\">Edit</span>",cli->id);
	strcat( cell[11], temp );
	strcat( cell[11], "</span>");

}

void http_send_newcamd(int sock, http_request *req) // page, div, row
{
	char http_buf[2048];
	char cell[13][2048];
	struct tcp_buffer_data tcpbuf;
	struct cs_client_data *cli;

	//  Get Params
	char *str_list = isset_get( req, "list");
	int get_list = LIST_ALL;
	if (str_list) {
		if (!strcmp(str_list,"connected")) get_list = LIST_CONNECTED;
		else if (!strcmp(str_list,"all")) get_list = LIST_ALL;
		else str_list=NULL;
	}
	if (!str_list) str_list = "all";
	// Param 'action'
	char *str_action = isset_get( req, "action");
	int get_action;
	if (str_action) {
		if (!strcmp(str_action,"div")) get_action = ACTION_DIV;
		else if (!strcmp(str_action,"row")) get_action = ACTION_ROW;
		else if (!strcmp(str_action,"xml")) get_action = ACTION_XML; // Get Clients info in xml
		else if (!strcmp(str_action,"disable")) get_action = ACTION_DISABLE;
		else if (!strcmp(str_action,"enable")) get_action = ACTION_ENABLE;
		else if (!strcmp(str_action,"status")) get_action = ACTION_STATUS;
		else if (!strcmp(str_action,"debug")) get_action = ACTION_DEBUG;
		else str_action = NULL;
	}
	if (!str_action) { str_action = "page"; get_action = ACTION_PAGE; }

	// Profile ID
	char *str_pid = isset_get( req, "pid");
	int get_pid;
	if (str_pid) get_pid = atoi(str_pid); else get_pid = 0;
	struct cardserver_data *cs = getcsbyid(get_pid);
////
	if (get_action==ACTION_XML) {
		tcp_init(&tcpbuf);
		tcp_writestr(&tcpbuf, sock, "HTTP/1.1 200 OK\r\nAccept-Ranges: bytes\r\nCache-Control: no-cache, no-store, must-revalidate\r\nConnection: close\r\nContent-Type: application/xml\r\n\r\n");

		tcp_writestr(&tcpbuf, sock, "<multics>");

		struct cardserver_data *srv;
		if (cs) srv = cs; else srv = cfg.cardserver;
		while (srv) {
			tcp_writestr(&tcpbuf, sock, "\n<newcamd>");
			sprintf(http_buf, "<id>%d</id>", srv->id); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			sprintf(http_buf, "<port>%d</port>", srv->newcamd.port); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			sprintf(http_buf, "<status>%d</status>", (srv->newcamd.handle>0) ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			uint32_t ticks = GetTickCount();
			struct cs_client_data *cli = srv->newcamd.client;
			while (cli) {
				tcp_writestr(&tcpbuf, sock, "<user>");
				sprintf(http_buf, "<name>%s</name>", cli->user); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				if (cli->connection.status>0) {
					tcp_writestr(&tcpbuf, sock, "<status>1</status>");
					sprintf( http_buf,"<ip>%s</ip>", (char*)ip2string(cli->ip) ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					char *p = getcountrycodebyip(cli->ip);
					if (p) sprintf(http_buf, "<country>%s</country>", p); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					uint32_t d = (ticks - cli->connection.time)/1000;
					sprintf(http_buf, "<connected>%02dd %02d:%02d:%02d</connected>", d/(3600*24), (d/3600)%24, (d/60)%60, d%60); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				}
				else {
					sprintf(http_buf, "<status>%d</status>",cli->flags&0x0E);
					tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				}
				tcp_writestr(&tcpbuf, sock, "</user>");
				cli = cli->next;
			}
			tcp_writestr(&tcpbuf, sock, "\n</newcamd>");

			if (cs) break; else srv = srv->next;
		}
		tcp_writestr(&tcpbuf, sock, "\n</multics>");
		tcp_flush(&tcpbuf, sock);
		return;
	}

	char *id = isset_get( req, "id");
	if (id)	{ // XML
		int i = atoi(id);
		struct cs_client_data *cli = getnewcamdclientbyid(i);
		if (!cli) return;
		// Send XML CELLS
		getnewcamdclientcells(cli,cell);
		for(i=0; i<13; i++) xmlescape( cell[i] );
		char buf[9000] = "";
		snprintf( buf, sizeof(buf), "<newcamd>\n<c0>%s</c0>\n<c1>%s</c1>\n<c2>%s</c2>\n<c3>%s</c3>\n<c4>%s</c4>\n<c5>%s</c5>\n<c6>%s</c6>\n<c7>%s</c7>\n<c8>%s</c8>\n<c9>%s</c9>\n<c10>%s</c10>\n<c11>%s</c11>\n<c12>%s</c12>\n</newcamd>\n",cell[0],cell[1],cell[2],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11],cell[12] );
		http_send_xml( sock, req, buf, strlen(buf));
		return;
	}

	tcp_init(&tcpbuf);
	tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok) ); // header tambem no div (XHR exige status line)
	if (get_action==ACTION_PAGE) {
		tcp_write(&tcpbuf, sock, http_html, strlen(http_html) );
		tcp_write(&tcpbuf, sock, http_head, strlen(http_head) );
		sprintf( http_buf, html_title, cfg.http.title, "Newcamd"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_write(&tcpbuf, sock, http_link, strlen(http_link) );
		tcp_write(&tcpbuf, sock, http_style, strlen(http_style) );
		// JS
        tcp_write(&tcpbuf, sock, http_javascript, strlen(http_javascript) );
		tcp_writestr(&tcpbuf, sock, "\n<script type='text/javascript'>");
		// ACTIONS REQUEST
		tcp_writestr(&tcpbuf, sock, "\nfunction imgrequest( url, el )\n{\n	var httpRequest;\n	try { httpRequest = new XMLHttpRequest(); }\n	catch (trymicrosoft) { try { httpRequest = new ActiveXObject('Msxml2.XMLHTTP'); } catch (oldermicrosoft) { try { httpRequest = new ActiveXObject('Microsoft.XMLHTTP'); } catch(failed) { httpRequest = false; } } }\n	if (!httpRequest) { alert('Your browser does not support Ajax.'); return false; }\n	if ( typeof(el)!='undefined' ) {\n		el.onclick = null;\n		el.style.opacity = '0.7';\n		httpRequest.onreadystatechange = function()\n		{\n			if (httpRequest.readyState == 4) if (httpRequest.status == 200) el.style.opacity = '0.3';\n		}\n	}\n	httpRequest.open('GET', url, true);\n	httpRequest.send(null);\n}\n");
		// UPD ROW
		tcp_writestr(&tcpbuf, sock, "\nfunction xmlupdateRow( xmlDoc, id )\n{\n	var row = document.getElementById(id);\n	if (!row) return;\n	for (var ci=0; ci<12; ci++) {\n		var el = xmlDoc.getElementsByTagName('c'+ci)[0];\n		if (el && el.childNodes[0]) row.cells.item(ci).innerHTML = el.childNodes[0].nodeValue;\n	}\n}\n");
		char url[256];
		sprintf( url, "'/newcamd?id='+idx");
		sprintf( http_buf, HTTP_UPDATE_ROW, url);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		// UPD DIV
		sprintf( url, "/newcamd?pid=%d&list=%s&action=div", get_pid, str_list);
		sprintf( http_buf, HTTP_UPDATE_DIV, cfg.http.autorefresh*1000, url);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		//
		tcp_writestr(&tcpbuf, sock, "\nfunction start()\n{\n	setautorefresh(autorefresh);\n}");
		tcp_writestr(&tcpbuf, sock, "\n</script>\n");
		//
		tcp_write(&tcpbuf, sock, http_head_, strlen(http_head_) );
		tcp_writestr(&tcpbuf, sock, "\n<body onload=\"start();\">");
		tcp_write_menu(&tcpbuf, sock,PAGE_NEWCAMD);
		// DIV
		tcp_writestr(&tcpbuf, sock, "<div id='mainDiv'>");
	}
	// Info do servico local (v1.51): um servico por perfil
	// fix v1.70.10: estava dentro do "if (get_action==ACTION_PAGE)", por isso so' aparecia no
	// carregamento inicial da pagina -- o updateDiv()/autorefresh (action=div) substitui TODO o
	// innerHTML do #mainDiv, e como esse pedido nunca incluia este bloco, o bloco "desaparecia"
	// a cada refresh automatico ou logo apos clicar em qualquer botao on/off/delete (que chama
	// setTimeout('updateDiv()', ...)). Movido para fora do bloco ACTION_PAGE para ser sempre
	// incluido, tanto no full-page load como no div-refresh.
	{
		http_service_open(&tcpbuf, sock, "Newcamd server (profiles / local services)");
		struct cardserver_data *pcs = cfg.cardserver;
		while (pcs) {
			int pt, pc, pa;
			cs_clients( pcs, &pt, &pc, &pa );
			char keyinfo[64];
			http_key14hex( pcs->newcamd.key, keyinfo, sizeof(keyinfo) );
			char pname[64];
			sprintf( pname, "[%s]", pcs->name );
			http_service_row(&tcpbuf, sock, pname, "MultiCS r1000 v"VERSION_STR, keyinfo, pcs->newcamd.port,
				IS_DISABLED(pcs->flags)?1:0, pcs->newcamd.handle>0, pt);
			pcs = pcs->next;
		}
		http_service_close(&tcpbuf, sock);
	}

	sprintf( http_buf, "<select style=\"width:200px;\" onchange=\"parent.location.href='/newcamd?pid='+this.value\"> ><option value=0>All Profiles(%d)</option>", total_profiles());
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	struct cardserver_data *tmp = cfg.cardserver;
	while (tmp) {
		if (tmp->id==get_pid) sprintf( http_buf, "<option value=%d selected> [%d] %s </option>", tmp->id, tmp->newcamd.port, tmp->name);
		else sprintf( http_buf, "<option value=%d> [%d] %s </option>", tmp->id, tmp->newcamd.port, tmp->name);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tmp = tmp->next;
	}
	sprintf( http_buf, "</select> ");
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

	//
	int total, connected, active;
	if (cs) cs_clients( cs, &total, &connected, &active ); else cs_allclients( &total, &connected, &active );
	char *class1 = "button"; char *class2 = "sbutton";
	char *class;
	if (get_list==LIST_ACTIVE) class = class2; else class = class1;
	sprintf( http_buf, " <input type=button class=%s onclick=\"parent.location='/newcamd?pid=%d&amp;list=active'\" value='Active Clients(%d)'>", class, get_pid,active);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	if (get_list==LIST_CONNECTED) class = class2; else class = class1;
	sprintf( http_buf, " <input type=button class=%s onclick=\"parent.location='/newcamd?pid=%d&amp;list=connected'\" value='Connected Clients(%d)'>", class, get_pid,connected);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	if (get_list==LIST_ALL) class = class2; else class = class1;
	sprintf( http_buf, " <input type=button class=%s onclick=\"parent.location='/newcamd?pid=%d&amp;list=all'\" value='All Clients(%d)'>", class, get_pid,total);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );


	//NEWCAMD CLIENTS
	if (cs) {
		//
		sprintf( http_buf, "<br><table class=maintable width=100%%><tr><th style='text-align:center'>Client</th><th style='text-align:center'>Protocolo</th><th style='text-align:center'>IP</th><th style='text-align:center'>Connected</th><th style='text-align:center'>Logins</th><th style='text-align:center'>ECM Total</th><th style='text-align:center'>ECM Accepted</th><th style='text-align:center'>ECM OK</th><th style='text-align:center'>ECM Time</th><th style='text-align:center'>Channel Name</th><th style='text-align:center'>CAID : IDENT : SID</th><th style='width:110px;min-width:110px;text-align:center'>Actions</th></tr>\n");
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		cli = cs->newcamd.client;
		int alt=0;

		if (get_list==LIST_ACTIVE) {
			while (cli) {
				if ( (cli->connection.status>0)&&((GetTickCount()-cli->lastecmtime) < 20000) ) {
					if (alt==1) alt=2; else alt=1;
					getnewcamdclientcells(cli, cell);
					snprintf( http_buf, sizeof(http_buf),"<tr id=\"Row%d\" class=\"alt%d row-%s\" onMouseOver='setupdateRow(%d)' onMouseOut='setupdateRow(0)'> <td>%s</td><td align=center>%s</td><td align=center>%s</td><td align=center class=\"%s\">%s</td><td align=center>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td></tr>\n",cli->id,alt,cell[12],cli->id,cell[0],cell[1],cell[2],cell[12],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11]);
					tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				}
				cli = cli->next;
			}
		}
		else if (get_list==LIST_ALL) {
			while (cli) {
				if (alt==1) alt=2; else alt=1;
				getnewcamdclientcells(cli, cell);
				snprintf( http_buf, sizeof(http_buf),"<tr id=\"Row%d\" class=\"alt%d row-%s\" onMouseOver='setupdateRow(%d)' onMouseOut='setupdateRow(0)'> <td>%s</td><td align=center>%s</td><td align=center>%s</td><td align=center class=\"%s\">%s</td><td align=center>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td></tr>\n",cli->id,alt,cell[12],cli->id,cell[0],cell[1],cell[2],cell[12],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11]);
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				cli = cli->next;
			}
		}
		else if (get_list==LIST_CONNECTED) {
			while (cli) {
				if (cli->connection.status>0) {
					if (alt==1) alt=2; else alt=1;
					getnewcamdclientcells(cli, cell);
					snprintf( http_buf, sizeof(http_buf),"<tr id=\"Row%d\" class=\"alt%d row-%s\" onMouseOver='setupdateRow(%d)' onMouseOut='setupdateRow(0)'> <td>%s</td><td align=center>%s</td><td align=center>%s</td><td align=center class=\"%s\">%s</td><td align=center>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td></tr>\n",cli->id,alt,cell[12],cli->id,cell[0],cell[1],cell[2],cell[12],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11]);
					tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				}
				cli = cli->next;
			}
		}
	
		sprintf( http_buf, "</table>");
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
	else {
		//
		sprintf( http_buf, "<br><table class=maintable width=100%%><tr><th style='text-align:center'>Client</th><th style='text-align:center'>Protocolo</th><th style='text-align:center'>IP</th><th style='text-align:center'>Connected</th><th style='text-align:center'>Logins</th><th style='text-align:center'>ECM Total</th><th style='text-align:center'>ECM Accepted</th><th style='text-align:center'>ECM OK</th><th style='text-align:center'>ECM Time</th><th style='text-align:center'>Channel Name</th><th style='text-align:center'>CAID : IDENT : SID</th><th style='width:110px;min-width:110px;text-align:center'>Actions</th></tr>\n");
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

		int alt=0;
		struct cardserver_data *cs = cfg.cardserver;
		while (cs) {
			int total, connected, active;
			cs_clients( cs, &total, &connected, &active );
			if ( (get_list==LIST_ACTIVE) && active ) {
				sprintf( http_buf, "<tr><td class=alt3 colspan=12>%s (%d)</td></tr>\n", cs->name, active); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				cli = cs->newcamd.client;
				while (cli) {
					if ( (cli->connection.status>0)&&((GetTickCount()-cli->lastecmtime) < 20000) ) {
						if (alt==1) alt=2; else alt=1;
						getnewcamdclientcells(cli, cell);
						snprintf( http_buf, sizeof(http_buf),"<tr id=\"Row%d\" class=\"alt%d row-%s\" onMouseOver='setupdateRow(%d)' onMouseOut='setupdateRow(0)'> <td>%s</td><td align=center>%s</td><td align=center>%s</td><td align=center class=\"%s\">%s</td><td align=center>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td></tr>\n",cli->id,alt,cell[12],cli->id,cell[0],cell[1],cell[2],cell[12],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11]);
						tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					}
					cli = cli->next;
				}
			}
			else if ( (get_list==LIST_ALL) && total ) {
				sprintf( http_buf, "<tr><td class=alt3 colspan=12>%s (%d)</td></tr>\n", cs->name, total); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				cli = cs->newcamd.client;
				while (cli) {
					if (alt==1) alt=2; else alt=1;
					getnewcamdclientcells(cli, cell);
					snprintf( http_buf, sizeof(http_buf),"<tr id=\"Row%d\" class=\"alt%d row-%s\" onMouseOver='setupdateRow(%d)' onMouseOut='setupdateRow(0)'> <td>%s</td><td align=center>%s</td><td align=center>%s</td><td align=center class=\"%s\">%s</td><td align=center>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td></tr>\n",cli->id,alt,cell[12],cli->id,cell[0],cell[1],cell[2],cell[12],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11]);
					tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					cli = cli->next;
				}
			}
			else if ( (get_list==LIST_CONNECTED) && connected ) {
				sprintf( http_buf, "<tr><td class=alt3 colspan=12>%s (%d)</td></tr>\n", cs->name, connected); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				cli = cs->newcamd.client;
				while (cli) {
					if (cli->connection.status>0) {
						if (alt==1) alt=2; else alt=1;
						getnewcamdclientcells(cli, cell);
						snprintf( http_buf, sizeof(http_buf),"<tr id=\"Row%d\" class=\"alt%d row-%s\" onMouseOver='setupdateRow(%d)' onMouseOut='setupdateRow(0)'> <td>%s</td><td align=center>%s</td><td align=center>%s</td><td align=center class=\"%s\">%s</td><td align=center>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td><td>%s</td></tr>\n",cli->id,alt,cell[12],cli->id,cell[0],cell[1],cell[2],cell[12],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11]);
						tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					}
					cli = cli->next;
				}
			}
			cs = cs->next;
		}
		sprintf( http_buf, "</table>");
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}

	if (get_action==ACTION_PAGE) {
		tcp_writestr(&tcpbuf, sock, "</div></body></html>");
	}

	tcp_flush(&tcpbuf, sock);
}


///////////////////////////////////////////////////////////////////////////////
void http_send_newcamd_client(int sock, http_request *req)
{
	char http_buf[4*MAX_ECM_SIZE]; // v1.70.26: dump de ECM grande nao cabia em 2048
	struct tcp_buffer_data tcpbuf;
	char *str_id = isset_get( req, "id");
	if (!str_id) { http_send_redirect(sock, "/newcamd"); return; } //error
	int get_id = atoi(str_id);
	//
	struct cs_client_data *cli = getnewcamdclientbyid( get_id );
	if (!cli) { http_send_redirect(sock, "/newcamd"); return; }
	// Action
	char *str_action = isset_get( req, "action");
	int get_action = 0;
	if (str_action) {
		if (!strcmp(str_action,"div")) get_action = 1;
		else if (!strcmp(str_action,"row")) get_action = 2;
		else if (!strcmp(str_action,"disable")) get_action = 3;
		else if (!strcmp(str_action,"enable")) get_action = 4;
		else if (!strcmp(str_action,"status")) get_action = 5;
		else if (!strcmp(str_action,"info")) get_action = 6; // XML info
		else if (!strcmp(str_action,"debug")) get_action = 7;
		else if (!strcmp(str_action,"dbginfo")) get_action = 8;
		else if (!strcmp(str_action,"delete")) get_action = 9; // v1.51: DELETE persistente
		else str_action = NULL;
	}
	if (!str_action) str_action = "page";
	//
	if (get_action==8) {
		char dbg[1536];
		sprintf( dbg, "<div class='dbginfo'><b>%s</b> | IP: %s | Status: %s | Logins: %d (err %d, dif IP %d)<br>ECM: %d requests, %d denied, %d OK | Last ECM: %us ago | Last DCW: %us ago<br>Last channel: %04x:%06x:%04x (%dms)%s | Type: %d | Flags: 0x%08x | Profile: %s</div>",
			cli->user, (char*)ip2string(cli->ip),
			cli->connection.status>0?"CONNECTED":(cli->connection.status<0?"CONNECTING...":"OFFLINE"),
			cli->nblogin, cli->nbloginerror, cli->nbdiffip,
			cli->ecmnb, cli->ecmdenied, cli->ecmok,
			(int)(cli->lastecmtime?(GetTickCount()-cli->lastecmtime)/1000:0),
			(int)(cli->lastdcwtime?(GetTickCount()-cli->lastdcwtime)/1000:0),
			cli->lastecm.caid, cli->lastecm.prov, cli->lastecm.sid, cli->lastecm.decodetime,
			(cli->lastecm.status==2)?" <span class=nok-yellow>NOK (BISS EMU)</span>":"",
			cli->type, cli->flags, cli->cs?cli->cs->name:"-");
		http_send_text(sock, dbg);
		return;
	}
	if (get_action==3) {
		cli->flags |= FLAG_DISABLE;
		if (cli->connection.status>0) cs_disconnect_cli(cli);
		// v1.51: persistente - comenta a linha USER no Clients.cfg
		{
			char match[192];
			sprintf( match, "USER: %s", cli->user);
			config_line_edit("Clients.cfg", match, 0);
		}
		http_send_ok(sock);
		return;
	}
	else if (get_action==4) {
		cli->flags &= ~FLAG_DISABLE;
		// v1.51: persistente - descomenta a linha USER no Clients.cfg
		{
			char match[192];
			sprintf( match, "USER: %s", cli->user);
			config_line_edit("Clients.cfg", match, 1);
		}
		http_send_ok(sock);
		return;
	}
	else if (get_action==9) {
		// v1.51: DELETE - remove a linha USER do Clients.cfg
		cli->flags |= (FLAG_DELETE|FLAG_DISABLE);
		if (cli->connection.status>0) cs_disconnect_cli(cli);
		{
			char match[192];
			sprintf( match, "USER: %s", cli->user);
			config_line_edit("Clients.cfg", match, 2);
		}
		http_send_ok(sock);
		return;
	}
	else if (get_action==5) {
		if (cli->connection.status>0) http_send_text(sock,"connected"); else http_send_text(sock,"disconnected");
		return;
	}
	else if (get_action==7) {
		flagdebug = getdbgflag( DBG_NEWCAMD, cli->pid, cli->id);
		http_send_ok(sock);
		return;
	}
	//
	tcp_init(&tcpbuf);
	tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok) );
	if (get_action==0) {
		tcp_write(&tcpbuf, sock, http_html, strlen(http_html) );
		tcp_write(&tcpbuf, sock, http_head, strlen(http_head) );
		sprintf( http_buf, html_title, cfg.http.title, "Newcamd Client"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_write(&tcpbuf, sock, http_link, strlen(http_link) );
		tcp_write(&tcpbuf, sock, http_style, strlen(http_style) );
		// JS
        tcp_write(&tcpbuf, sock, http_javascript, strlen(http_javascript) );
		tcp_writestr(&tcpbuf, sock, "\n<script type='text/javascript'>");
		// UPD DIV
		char url[256];
		sprintf( url, "/newcamdclient?id=%d&action=div", get_id);
		sprintf( http_buf, HTTP_UPDATE_DIV, cfg.http.autorefresh*1000, url);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		//
		tcp_writestr(&tcpbuf, sock, "\nfunction start()\n{\n	setautorefresh(autorefresh);\n}");
		tcp_writestr(&tcpbuf, sock, "\n</script>\n");
		tcp_write(&tcpbuf, sock, http_head_, strlen(http_head_) );
		tcp_writestr(&tcpbuf, sock, "<body onload=\"start();\">");
		tcp_write_menu(&tcpbuf, sock,0);
		// DIV
		tcp_writestr(&tcpbuf, sock, "<div id='mainDiv'>");
	}
	//
	tcp_writestr(&tcpbuf, sock, "<table style=\"padding:0px; margin:0px;\" width=\"100%%\"><tbody>\n" );
	tcp_writestr(&tcpbuf, sock, "<tr><td style=\"vertical-align:top; width:400px;\">\n" );
	//
	tcp_writestr(&tcpbuf, sock, "<table class=infotable><tbody>\n<tr><th colspan=2>Newcamd Client Informations</th></tr>\n" );
	// Profile
	struct cardserver_data *cs = getcsbyid( cli->pid );
	if (cs) {
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Profile</td><td class=right><a href='/profile?id=%d'>%s</a></td></tr>\n", cs->id, cs->name);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
	// NAME
	snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>User name</td><td class=right>%s</td></tr>\n",cli->user);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	// Connection Time
	if (cli->connection.status>0) {
		tcp_writestr(&tcpbuf, sock, "<tr><td class=left>Status</td><td class=right>Connected</td></tr>\n");
		uint32_t d = (GetTickCount()-cli->connection.time)/1000;
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Connection time</td><td class=right>%02dd %02d:%02d:%02d</td></tr>\n", d/(3600*24), (d/3600)%24, (d/60)%60, d%60);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		// IP
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>IP Address</td><td class=right>%s</td></tr>\n",(char*)ip2string(cli->ip) );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		// Program ID
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Client Program</td><td class=right>%s(%04x)</td></tr>",programid(cli->progid), cli->progid );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
	else {
		tcp_writestr(&tcpbuf, sock, "<tr><td class=left>Status</td><td class=right>Disconnected</td></tr>\n");
		if ( cli->connection.status<=0 && cli->connection.lastseen) {
			uint32_t d = (GetTickCount()-cli->connection.lastseen)/1000;
			snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Last Seen</td><td class=right>%02dd %02d:%02d:%02d</td></tr>\n", d/(3600*24),(d/3600)%24,(d/60)%60,d%60);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		}
	}
	// UPTIME
	if ( cli->connection.uptime || (cli->connection.status>0) ) {
		uint32_t uptime;
		if (cli->connection.status>0) uptime = (GetTickCount()-cli->connection.time)+cli->connection.uptime; else uptime = cli->connection.uptime;
		uptime /= 1000;
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Uptime</td><td class=right>%02dd %02d:%02d:%02d</td></tr>",uptime/(3600*24),(uptime/3600)%24,(uptime/60)%60,uptime%60);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
#ifdef CHECK_NEXTDCW
	snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>DCW CHECK</td><td class=right>%s</td></tr>", yesno(cli->dcwcheck) );
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
#endif
	tcp_writestr(&tcpbuf, sock, "</tbody></table><br>\n" );

	// INFO
	struct client_info_data *info = cli->info;
	if (info) {
		tcp_writestr(&tcpbuf, sock, "<table class=\"infotable\"><tbody>\n" );
		tcp_writestr(&tcpbuf, sock, "<tr><th colspan=2>Additional Informations</th></tr>\n" );
		while (info) {
			snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>%s</td><td class=right>%s</td></tr>\n",info->name,info->value);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			info = info->next;
		}
		tcp_writestr(&tcpbuf, sock, "</tbody></table><br>\n" );
	}

	// Ecm Stat
	tcp_writestr(&tcpbuf, sock, "<table class=\"infotable\"><tbody>\n" );
	tcp_writestr(&tcpbuf, sock, "<tr><th colspan=2>ECM Statistics</th></tr>\n" );
	int ecmaccepted = cli->ecmnb-cli->ecmdenied;
	sprintf( http_buf, "<tr><td class=left>Total ECM requests</td><td class=right>%d</td></tr>\n", cli->ecmnb);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	sprintf( http_buf, "<tr><td class=left>Accepted ECM requests</td><td class=right>%d</td></tr>\n", ecmaccepted);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	sprintf( http_buf, "<tr><td class=left>Good ECM answer</td><td class=right>%d</td></tr>\n", cli->ecmok);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	//Ecm Time
	if (cli->ecmok) {
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Average Time</td><td class=right>%d ms</td></tr>\n",(cli->ecmoktime/cli->ecmok) );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
#ifdef SRV_CSCACHE
	sprintf( http_buf, "<tr><td class=left>Cached DCW</td><td class=right>%d</td></tr>\n", cli->cachedcw);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
#endif
	// Freeze
	snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Total Freeze</td><td class=right>%d</td></tr>\n", cli->freeze);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	tcp_writestr(&tcpbuf, sock, "</tbody></table><br>\n" );


	tcp_writestr(&tcpbuf, sock, "</td><td style=\"vertical-align:top;\">\n" );

	//Last Used Share
	if ( cli->lastecm.caid ) {
		tcp_writestr(&tcpbuf, sock, "<table class=\"infotable\"><tbody>\n" );
		tcp_writestr(&tcpbuf, sock, "<tr><th>Last Used share</th></tr>\n");
		// Decode Status
		if (cli->lastecm.status)
			snprintf( http_buf, sizeof(http_buf),"<tr><td>Decode success</td></tr>\n");
		else
			snprintf( http_buf, sizeof(http_buf),"<tr><td>Decode failed</td></tr>\n");
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		// Channel
		snprintf( http_buf, sizeof(http_buf),"<tr><td>Channel %s (%dms) %s</td></tr>\n", getchname(cli->lastecm.caid, cli->lastecm.prov, cli->lastecm.sid) , cli->lastecm.decodetime, str_laststatus[cli->lastecm.status] );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

		// Server
		if ( (GetTickCount()-cli->ecm.recvtime) < 20000 ) {
			// From ???
			if (cli->lastecm.status) {
				tcp_writestr(&tcpbuf, sock, "<tr><td>From ");
				src2string(cli->lastecm.dcwsrctype, cli->lastecm.dcwsrcid, http_buf );
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				tcp_writestr(&tcpbuf, sock, "</td></tr>");
			}
			// Last ECM
			ECM_DATA *ecm = cli->lastecm.request;
			// ECM
			snprintf( http_buf, sizeof(http_buf),"<tr><td>ECM(%d): ", ecm->ecmlen); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			array2hex( ecm->ecm, http_buf, ecm->ecmlen );	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			sprintf( http_buf,"</td></tr>\n"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			// DCW
			if (cli->lastecm.status) {
				snprintf( http_buf, sizeof(http_buf),"<tr><td>CW: ");	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				array2hex( ecm->cw, http_buf, 16 );	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				sprintf( http_buf,"</td></tr>\n"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
#ifdef CHECK_NEXTDCW
			if ( ecm->lastdecode.ecm && (ecm->lastdecode.counter>0) ) {
				snprintf( http_buf, sizeof(http_buf),"<tr><td>Previous CW: "); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				array2hex( ecm->lastdecode.dcw, http_buf, 16 ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				tcp_writestr(&tcpbuf, sock, "</td></tr>\n");
				if (ecm->lastdecode.error) {
					snprintf( http_buf, sizeof(http_buf),"<tr><td>Errors = %d</td></tr>\n", ecm->lastdecode.error);
					tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				}
				snprintf( http_buf, sizeof(http_buf),"<tr><td>Total Cycles = %d</td></tr>\n<tr><td>ECM Interval = %ds</td></tr>\n", ecm->lastdecode.counter, ecm->lastdecode.dcwchangetime/1000);
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
#endif
			// Last used share (status do ultimo decode)
			if (cli->lastecm.status==1) {
				tcp_writestr(&tcpbuf, sock, "<tr><td class=success>Decode Success</td></tr>");
			}
			else if (cli->lastecm.status==2) {
				snprintf( http_buf, sizeof(http_buf),"<tr><td class=nok-yellow>channel %s (%dms) NOK (BISS EMU)</td></tr>", getchname(cli->lastecm.caid, cli->lastecm.prov, cli->lastecm.sid), cli->lastecm.decodetime);
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
			//
			if (ecm->server[0].srvid) {
				sprintf( http_buf, "<tr><td><table class='infotable'><tbody><tr><th width='30px'>ID</th><th width='250px'>Server</th><th width='50px'>Status</th><th width='70px'>Start time</th><th width='70px'>End time</th><th width='90px'>Elapsed time</th><th>CW</th></tr></tbody>");
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				int i;
				for(i=0; i<20; i++) {
					if (!ecm->server[i].srvid) break;
					char* str_srvstatus[] = { "WAIT", "OK", "NOK", "BUSY" };
					struct server_data *srv = getsrvbyid(ecm->server[i].srvid);
					if (srv) {
						snprintf( http_buf, sizeof(http_buf),"<tr><td>%d</td><td>%s:%d</td><td>%s</td><td>%dms</td>", i+1, srv->host->name, srv->port, str_srvstatus[ecm->server[i].flag], ecm->server[i].sendtime - ecm->recvtime );
						tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
						// Recv Time
						if (ecm->server[i].statustime>ecm->server[i].sendtime)
							sprintf( http_buf,"<td>%dms</td><td>%dms</td>", ecm->server[i].statustime - ecm->recvtime, ecm->server[i].statustime-ecm->server[i].sendtime );
						else
							sprintf( http_buf,"<td>--</td><td>--</td>");
						tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
						// DCW
						if (ecm->server[i].flag==ECM_SRV_REPLY_GOOD) {
							sprintf( http_buf,"<td>"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
							array2hex( ecm->server[i].dcw, http_buf, 16 );	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
							sprintf( http_buf,"</td>"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
						}
						else {
							sprintf( http_buf,"<td>--</td>");
							tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
						}
						sprintf( http_buf,"</tr>");
						tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					}
				}
				tcp_writestr(&tcpbuf, sock, "</tbody></table></td></tr>\n" );
			}
		}
		tcp_writestr(&tcpbuf, sock, "</tbody></table><br>\n" );
	}

	// Current Busy Ecm
	if (cli->ecm.busy) {
		ECM_DATA *ecm = cli->ecm.request;
		if (ecm) http_send_ecmstatus(&tcpbuf, sock, ecm);
	}

	tcp_writestr(&tcpbuf, sock, "</td></tr></tbody></table>" );

	if (get_action==0) {
		tcp_writestr(&tcpbuf, sock, "</div>");
		tcp_writestr(&tcpbuf, sock, "</body></html>");
	}
	tcp_flush(&tcpbuf, sock);
}


void http_send_profile(int sock, http_request *req)
{
	char http_buf[1024];
	struct tcp_buffer_data tcpbuf;
	// Get Profile
	int get_id = 0;
	char *str_id = isset_get( req, "id");
	if (str_id)	get_id = atoi(str_id);
	struct cardserver_data *cs = getcsbyid(get_id);
	if (!cs) {
		// perfil comentado no profiles.cfg (ou inexistente): vai para a lista, onde o ON existe
		http_send_redirect(sock, "/profiles");
		return;
	}
	// Action
	char *str_action = isset_get( req, "action");
	int get_action = 0;
	if (str_action) {
		if (!strcmp(str_action,"div")) get_action = 1;
		else if (!strcmp(str_action,"row")) get_action = 2;
		else if (!strcmp(str_action,"disable")) get_action = 3;
		else if (!strcmp(str_action,"enable")) get_action = 4;
		else if (!strcmp(str_action,"status")) get_action = 5;
		else if (!strcmp(str_action,"xml")) get_action = 6; // XML info
		else if (!strcmp(str_action,"debug")) get_action = 7;
		else if (!strcmp(str_action,"dbginfo")) get_action = 8;
		else if (!strcmp(str_action,"off")) get_action = 9;  // comentar perfil no profiles.cfg
		else if (!strcmp(str_action,"on")) get_action = 10;  // descomentar perfil no profiles.cfg
		else str_action = NULL;
	}
	if (!str_action) str_action = "page";
	//
	if (get_action==9) {
		profile_config_toggle(cs->name, 0);
		http_send_ok(sock);
		return;
	}
	else if (get_action==10) {
		profile_config_toggle(cs->name, 1);
		http_send_ok(sock);
		return;
	}
	if (get_action==8) {
		char dbg[1536];
		int btotal, bconnected, bactive;
		cs_clients( cs, &btotal, &bconnected, &bactive );
		sprintf( dbg, "<div class='dbginfo'><b>%s</b> (id %d) | CAID: %04x | Port: %d | Clients: %d (%d connected)<br>ECM checks: DCW=%s | DCW timeout: %dms | Max servers: %d | Cache: %s%s%s%s%s%s</div>",
			cs->name, cs->id, cs->card.caid, cs->newcamd.port, btotal, bconnected,
			cs->option.dcw.check?"YES":"NO", cs->option.dcw.timeout, cs->option.server.max,
			cs->option.fallowcache?"ON":"OFF",
			IS_DISABLED(cs->flags)?" | DISABLED":"",
			cs->option.dcw.cak7?" | CAK7: ON":"",
			cs->option.ecmfilter.enable? (cs->option.ecmfilter.mode?" | ECM FILTER: DROP":" | ECM FILTER: LOGONLY"):"",
			cs->option.dcw.cycleengine?" | CYCLE ENGINE: ON":"",
			cs->option.ratelimit.sidtime||cs->option.ratelimit.maxecm?" | RATELIMIT: ON":"");
		http_send_text(sock, dbg);
		return;
	}
	if (get_action==3) {
		cs->flags |= FLAG_DISABLE;
		////////// cc_disconnect_cli(cli);
		http_send_ok(sock);
		return;
	}
	else if (get_action==4) {
		cs->flags &= ~FLAG_DISABLE;
		http_send_ok(sock);
		return;
	}
	else if (get_action==5) {
		if (IS_DISABLED(cs->flags)) http_send_text(sock,"active"); else http_send_text(sock,"inactive");
		return;
	}
	else if (get_action==7) {
		flagdebug = getdbgflag( DBG_NEWCAMD, cs->id, 0);
		http_send_ok(sock);
		return;
	}

	//
	tcp_init(&tcpbuf);
	tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok) );
	tcp_write(&tcpbuf, sock, http_html, strlen(http_html) );
	tcp_write(&tcpbuf, sock, http_head, strlen(http_head) );
	sprintf( http_buf, html_title, cfg.http.title, "Profile"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	tcp_write(&tcpbuf, sock, http_link, strlen(http_link) );
	tcp_write(&tcpbuf, sock, http_style, strlen(http_style) );
	tcp_write(&tcpbuf, sock, http_javascript, strlen(http_javascript) );
	tcp_write(&tcpbuf, sock, http_head_, strlen(http_head_) );
	tcp_write(&tcpbuf, sock, http_body, strlen(http_body) );
	tcp_write_menu(&tcpbuf, sock,0);

	sprintf( http_buf, "<input type=button onclick=\"parent.location='/newcamd?pid=%d'\" value='Newcamd Clients'>", cs->id);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

	sprintf( http_buf, "<br><br><div class=\"outer\"> <div class=\"top\"><b>Profile: %s</b><ul><li>Newcamd Port = %d</li>",cs->name, cs->newcamd.port);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	sprintf( http_buf, "<li>Network ID = %04X</li>", cs->option.onid);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	sprintf( http_buf, "<li>Caid = %04X</li><li>Providers =", cs->card.caid);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	int i;
	for (i=0;i<cs->card.nbprov;i++) {
		sprintf( http_buf, " %06x",cs->card.prov[i].id);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
	sprintf( http_buf, "</li><li>Total ECM = %d</li> <li>Accepted ECM = %d</li><li>Ecm OK = %d</li><li>Ecm Time = %dms</li><li>Total Cache Hits = %d</li><li>Instant Cache Hits = %d</li></ul>", cs->ecmaccepted+cs->ecmdenied, cs->ecmaccepted, cs->ecmok, cs->ecmoktime/(cs->ecmok+1), cs->hits.csp, cs->hits.instant.csp);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

	sprintf( http_buf, "</div><span style=\"float:right\"><table class=option border=1px cellspacing=0><tr><th width=150px>Option</th><th width=50px>Value</th></tr>");
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

	snprintf( http_buf, sizeof(http_buf),"<tr><td>ECM CHECK</td><td>%s</td></tr>", yesno(cs->option.checkecm)); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>ECM CHECK LENGTH</td><td>%s</td></tr>", yesno(cs->option.checkecmlength)); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>DCW TIMEOUT</td><td>%dms</td></tr>", cs->option.dcw.timeout); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>DCW RETRY</td><td>%d</td></tr>", cs->option.dcw.retry ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>DCW CHECK</td><td>%s</td></tr>", yesno(cs->option.dcw.check) ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>DCW HALFNULLED</td><td>%s</td></tr>", yesno(cs->option.dcw.halfnulled) ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
#ifdef DCWSWAP
	snprintf( http_buf, sizeof(http_buf),"<tr><td>DCW SWAP</td><td>%s</td></tr>", yesno(cs->option.dcw.swap) ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
#endif
	snprintf( http_buf, sizeof(http_buf),"<tr><td>DCW MAXFAILED</td><td>%d</td></tr>", cs->option.maxfailedecm); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>SERVER MAX</td><td>%d</td></tr>", cs->option.server.max); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>SERVER INTERVAL</td><td>%dms</td></tr>", cs->option.server.interval); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>SERVER TIMEOUT</td><td>%dms</td></tr>", cs->option.server.timeout); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>SERVER STANDBY</td><td>%ds (retry %dmin, maxfails %d)</td></tr>", cs->option.server.standby, cs->option.server.standbyretry, cs->option.server.standbymax); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
//	sprintf( http_buf,"<tr><td>SERVER TIMEPERECM:</td><td>%d</td></tr>", cs->option.server.timeperecm); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>SERVER VALIDECMTIME</td><td>%dms</td></tr>", cs->option.server.validecmtime); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>SERVER FIRST</td><td>%d</td></tr>", cs->option.server.first); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	//
	snprintf( http_buf, sizeof(http_buf),"<tr><td>ACCEPT NULL CAID</td><td>%s</td></tr>", yesno(cs->option.faccept0caid) ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>ACCEPT NULL PROVIDER</td><td>%s</td></tr>", yesno(cs->option.faccept0provider) ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>ACCEPT NULL SID</td><td>%s</td></tr>", yesno(cs->option.faccept0sid) ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	//
	snprintf( http_buf, sizeof(http_buf),"<tr><td>ENABLE CCCAM</td><td>%s</td></tr>", yesno(cs->option.fallowcccam) ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>ENABLE NEWCAMD</td><td>%s</td></tr>", yesno(cs->option.fallownewcamd) ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>ENABLE SKIPCWC</td><td>%s</td></tr>", yesno(cs->option.fallowskipcwc) ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>ENABLE NAGRA</td><td>%s (chk:%s prov:%s onbad:%s)</td></tr>", yesno(cs->option.nagra.enable), yesno(cs->option.nagra.chk), yesno(cs->option.nagra.prov), yesno(cs->option.nagra.onbad) ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>ENABLE HEALTH</td><td>%s</td></tr>", yesno(cs->option.health.enable) ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>DCW CAK7</td><td>%s%s</td></tr>", yesno(cs->option.dcw.cak7), cs->option.dcw.cak7inv?" (INVERSE)":"" ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>ECM FILTER</td><td>%s (%d regras)</td></tr>", cs->option.ecmfilter.enable?(cs->option.ecmfilter.mode?"DROP":"LOGONLY"):"OFF", cs->option.ecmfilter.nrules ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>DCW CYCLE ENGINE</td><td>%s (badcw ttl:%dm)</td></tr>", yesno(cs->option.dcw.cycleengine), cs->option.dcw.badcwttl ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>DCW DEADCHAN</td><td>%s (mintime:%dm, retry:%ds)</td></tr>", yesno(cs->option.dcw.deadchan), cs->option.dcw.deadchan_mintime, cs->option.dcw.deadchan_retry ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>DCW PACING</td><td>%dms (0=off)</td></tr>", cs->option.dcw.pacing ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>DCW RAWLOG</td><td>%s (log /var/log/multics-raw.log)</td></tr>", yesno(cs->option.dcw.rawlog) ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>ECMRATELIMIT</td><td>sid:%dms max:%d/s</td></tr>", cs->option.ratelimit.sidtime, cs->option.ratelimit.maxecm ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>ENABLE FALLBACK</td><td>%s</td></tr>", yesno(cs->option.fallback.enable) ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>ENABLE LITE</td><td>%s (channels:%d)</td></tr>", yesno(cs->option.fenablelite), lite_count() ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>ENABLE CACHE</td><td>%s</td></tr>", yesno(cs->option.fallowcache) ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
#ifdef CACHEEX
	snprintf( http_buf, sizeof(http_buf),"<tr><td>ENABLE CACHEEX</td><td>%s</td></tr>", yesno(cs->option.fallowcacheex) ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>CACHEEX MAXHOP</td><td>%d</td></tr>", cs->option.cacheex.maxhop ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	//sprintf( http_buf,"<tr><td>CACHEEX VALIDECMTIME</td><td>%dms</td></tr>", cs->option.cacheexvalidtime ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
#endif
	//
	snprintf( http_buf, sizeof(http_buf),"<tr><td>RETRY NEWCAMD</td><td>%d</td></tr>", cs->option.retry.newcamd); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>RETRY CCCAM</td><td>%d</td></tr>", cs->option.retry.cccam); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>CACHE TIMEOUT</td><td>%dms</td></tr>", cs->option.cachetimeout); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>CACHE SENDREQ</td><td>%s</td></tr>", yesno(cs->option.cachesendreq) ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	//sprintf( http_buf,"<tr><td>CACHE RESENDREQ</td><td>%s</td></tr>", yesno(cs->option.cacheresendreq) ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	snprintf( http_buf, sizeof(http_buf),"<tr><td>CACHE SENDREP</td><td>%s</td></tr>", yesno(cs->option.cachesendrep) ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	sprintf( http_buf, "</table></span></div><br><br>"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	tcp_writestr(&tcpbuf, sock, "<div style=\"clear:both\"></div>" );

	// Send Stat
	sprintf( http_buf, "<style type=\"text/css\">\n.mainborder\n{ background: #d2d2d2; border: 1px solid #0B198C; border-spacing: 0px; font: 10px verdana, geneva, lucida, 'lucida grande', arial, helvetica, sans-serif; padding: 1 2; }\n.redborder { background: #d25555; border-left: 1px solid #eee; border-right: 1px solid #eee; border-bottom: 1px solid #eee; border-spacing: 0px; font: 9px verdana, geneva, lucida, 'lucida grande', arial, helvetica, sans-serif; }\n.greenborder { background: #55d255; border-left: 1px solid #eee; border-right: 1px solid #eee; border-bottom: 1px solid #eee; border-spacing: 0px; font: 9px verdana, geneva, lucida, 'lucida grande', arial, helvetica, sans-serif; }\n.cacheborder { background: #5555e2; border-left: 1px solid #eee; border-right: 1px solid #eee; border-bottom: 1px solid #eee; border-spacing: 0px; font: 9px verdana, geneva, lucida, 'lucida grande', arial, helvetica, sans-serif; }\n</style>\n");
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
#ifdef SRV_CSCACHE
	sprintf( http_buf, "<style type=\"text/css\">\n.clientsborder { background: goldenrod; border-left: 1px solid #eee; border-right: 1px solid #eee; border-bottom: 1px solid #eee; border-spacing: 0px; font: 9px verdana, geneva, lucida, 'lucida grande', arial, helvetica, sans-serif; }\n</style>\n");
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
#endif
#ifdef CACHEEX
	sprintf( http_buf, "<style type=\"text/css\">\n.cacheexborder { background: darkblue; border-left: 1px solid #eee; border-right: 1px solid #eee; border-bottom: 1px solid #eee; border-spacing: 0px; font: 9px verdana, geneva, lucida, 'lucida grande', arial, helvetica, sans-serif; }\n</style>\n");
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
#endif
	if (cs->ecmok) {
		sprintf( http_buf, "\n<br><br><table class=\"mainborder\" width=100%%>"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		sprintf( http_buf, "<tr><td><div class=\"redborder\" style=\"height: 10px; width: 10px;\"></div> </td><td width=100%%>Total DCW number</td></tr><tr><td><div class=greenborder style=\"height: 10px; width: 10px;\"></div> </td><td width=100%%>Number of DCW from servers</td></tr><tr><td><div class=cacheborder style=\"height: 10px; width: 10px;\"></div> </td><td width=100%%>Number of DCW from Cache</td></tr><tr><td><div class=cacheexborder style=\"height: 10px; width: 10px;\"></div> </td><td width=100%%>Number of DCW from CacheEX</td></tr><tr><td><div class=clientsborder style=\"height: 10px; width: 10px;\"></div> </td><td width=100%%>Number of DCW from Newcamd/Mgcamd Clients</td></tr>\n"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		//Get Max of ttime
		int max=1;
		int timeout = cs->option.dcw.timeout * (cs->option.dcw.retry+1);
		if (timeout>10000) timeout = 10000;
		for(i=0; i<(timeout/100); i++) if (max<cs->ttime[i]) max=cs->ttime[i];
		for(i=0; i<(timeout/100); i++) {
			sprintf( http_buf, "<tr><td>%d.%ds</td><td>", i/10,i%10 );
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			// RED
			int width = cs->ttime[i]*100/max;
			if (width>10)
				sprintf( http_buf, "<div class=redborder style='height:3px; width:%d%%'><span style=\"float: right;\">%d</span></div>", width, cs->ttime[i] );
			else {
				if (!width && cs->ttime[i])
					sprintf( http_buf, "<div class=redborder style='height:2px; width:1px;'></div>");
				else
					sprintf( http_buf, "<div class=redborder style='height:2px; width:%d%%'></div>", width );
			}
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			// GREEN
			width = cs->ttimecards[i]*100/max;
			if ( !width && cs->ttimecards[i] )
				sprintf( http_buf, "<div class=greenborder style='height:2px; width:1px;'></div>");
			else
				sprintf( http_buf, "<div class=greenborder style='height:2px; width:%d%%'></div>", width );
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			// CACHE - BLUE
			width = cs->ttimecache[i]*100/max;
			if ( !width && cs->ttimecache[i] )
				sprintf( http_buf, "<div class=cacheborder style='height:2px; width:1px;'></div>");
			else
				sprintf( http_buf, "<div class=cacheborder style='height:2px; width:%d%%'></div>", width );
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			// CACHEEX
			width = cs->ttimecacheex[i]*100/max;
			if ( !width && cs->ttimecacheex[i] )
				sprintf( http_buf, "<div class=cacheexborder style='height:2px; width:1px;'></div>");
			else
				sprintf( http_buf, "<div class=cacheexborder style='height:2px; width:%d%%'></div>", width );
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
#ifdef SRV_CSCACHE
			// YELLOW
			width = cs->ttimeclients[i]*100/max;
			if ( !width && cs->ttimeclients[i] )
				sprintf( http_buf, "<div class=clientsborder style='height:2px; width:1px;'></div>");
			else
				sprintf( http_buf, "<div class=clientsborder style='height:2px; width:%d%%'></div>", width );
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
#endif
			//
			sprintf( http_buf, "</td></tr>");
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		}
		sprintf( http_buf, "</table><br>\n"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}

	// Runtime SIDS
	if (cs->deniedsids[0].sid) {
		sprintf( http_buf, "<br><b>Available Servers</b>");
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		int maxcards = 0;
		for(i=0; i<1024; i++) {
			if (cs->deniedsids[i].sid) {
				if (cs->deniedsids[i].nbsrv>maxcards) maxcards = cs->deniedsids[i].nbsrv;
			}
			else break;
		}

		int icard = 0;
		while(icard<=maxcards) {
			sprintf( http_buf, "<br>%d cards: ",icard);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			for(i=0; i<1024; i++)
				if (cs->deniedsids[i].sid) {
					if (cs->deniedsids[i].nbsrv==icard) {
						sprintf( http_buf, "%04x ", cs->deniedsids[i].sid);
						tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					}
				}
				else break;
			icard++;
		}
	}

	if (cs->sidlist.data) {
		sprintf( http_buf, "<br><table> <tr><th>SID:CHID:ECMLEN.CW1CYCLE</th> <th>ECMNB</td> <th>ECMOK</th> </tr>");
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

		int i;
		struct sid_chid_ecmlen_data *sids = cs->sidlist.data;
		for(i=0;i<MAX_SIDS;i++,sids++) {
			if (!sids->sid) break;
			sprintf( http_buf, "<tr> <td>%04x:%04x:%04x.%02x</td> <td>%d</td> <td>%d</td> </tr>", sids->sid, sids->chid, sids->ecmlen, sids->cw1cycle, sids->ecmnb, sids->ecmok );
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		}

		sprintf( http_buf, "</table>");
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

		// show sid file
		if (cs->card.nbprov==1) {
			struct sid_chid_ecmlen_data *sids = cs->sidlist.data;
			for(i=0;i<MAX_SIDS;i++,sids++) {
				if (!sids->sid) break;
				struct chninfo_data *chn = getchninfo(cs->card.caid, cs->card.prov[0].id, sids->sid);
				if (!chn) continue;
				if (sids->cw1cycle)
					sprintf( http_buf, "%04x:%06x:%04x.%02x \"%s\"<br>", cs->card.caid, cs->card.prov[0].id, sids->sid, sids->cw1cycle, chn->name );
				else
					sprintf( http_buf, "%04x:%06x:%04x \"%s\"<br>", cs->card.caid, cs->card.prov[0].id, sids->sid, chn->name );
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
		}
	}

	for(i=0; i<cs->card.nbprov; i++) {
		if (cs->card.prov[i].sidlist.data) {
			sprintf( http_buf, "<br><br>SIDLIST FOR PROVIDER: %06x<br><table> <tr><th>SID:CHID:ECMLEN.CW1CYCLE</th> <th>ECMNB</td> <th>ECMOK</th> </tr>",cs->card.prov[i].id);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			struct sid_chid_ecmlen_data *sids = cs->card.prov[i].sidlist.data;
			int j;
			for(j=0;j<MAX_SIDS;j++,sids++) {
				if (j>=cs->card.prov[i].sidlist.total) break;
				if (!sids->sid) break;
				sprintf( http_buf, "<tr> <td>%04x:%04x:%04x.%02x</td> <td>%d</td> <td>%d</td> </tr>", sids->sid, sids->chid, sids->ecmlen, sids->cw1cycle, sids->ecmnb, sids->ecmok );
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
			sprintf( http_buf, "</table>");
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

			tcp_writestr(&tcpbuf, sock, "<pre style='width:80%;height:50%; border:1 solid #777'>");
			sids = cs->card.prov[i].sidlist.data;
			for(i=0;i<MAX_SIDS;i++,sids++) {
				if (!sids->sid) break;
				struct chninfo_data *chn = getchninfo(cs->card.caid, cs->card.prov[0].id, sids->sid);
				if (!chn) continue;
				if (sids->cw1cycle)
					sprintf( http_buf, "%04x:%06x:%04x.%02x \"%s\"\n", cs->card.caid, cs->card.prov[0].id, sids->sid, sids->cw1cycle, chn->name );
				else
					sprintf( http_buf, "%04x:%06x:%04x \"%s\"\n", cs->card.caid, cs->card.prov[0].id, sids->sid, chn->name );
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
			tcp_writestr(&tcpbuf, sock, "</pre>");
		}
	}


	tcp_flush(&tcpbuf, sock);
}


////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////
////////////////////////////////////////////////////////////////////////////////

#ifdef CCCAM_SRV

void cccam_clients( struct cccam_server_data *cccam, int *total, int *connected, int *active )
{
	*total = 0;
	*connected = 0;
	*active = 0;
	struct cc_client_data *cli = cccam->client;
	while (cli) {
		(*total)++;
		if (cli->connection.status>0) {
			(*connected)++;
			if ( (GetTickCount()-cli->lastecmtime) < 20000 ) (*active)++;
		}
		cli=cli->next;
	}
}

void total_cccam_clients( struct config_data *cfg, int *total, int *connected, int *active )
{
	*total = 0;
	*connected = 0;
	*active = 0;
	struct cccam_server_data *cccam = cfg->cccam.server;
	while (cccam) {
		struct cc_client_data *cli = cccam->client;
		while (cli) {
			(*total)++;
			if (cli->connection.status>0) {
				(*connected)++;
				if ( (GetTickCount()-cli->lastecmtime) < 20000 ) (*active)++;
			}
			cli=cli->next;
		}
		cccam = cccam->next;
	}
}

void getcccamcells(struct cc_client_data *cli, char cell[13][2048])
{
	char temp[2048];
	unsigned int ticks = GetTickCount();
	unsigned int d;
	int i;
	for (i=0; i<13; i++) cell[i][0] = 0;
	// [0] CLIENT: user (+realname) + ponto de estado
	{
		const char *dotc = "o";
		if (cli->connection.status>0) {
			int eac = cli->ecmnb-cli->ecmdenied;
			int n = eac ? (cli->ecmok*100)/eac : 0;
			dotc = n>=90 ? "g" : (n>=60 ? "a" : "r");
		}
		else if (cli->flags&FLAG_DISABLE) dotc = "r";
		sprintf( cell[0],"<span class='dot %s'></span><a href='/cccamclient?id=%d'>%s</a>",dotc,cli->id,cli->realname?cli->realname:cli->user);
	}
	// [1] PROTOCOLO (versao CCcam + nodeid)
	if (strlen(cli->version)) sprintf( cell[1],"CCcam %s<br><span class='muted' style='font-size:11px'>%02x%02x%02x%02x%02x%02x%02x%02x</span>", cli->version, cli->nodeid[0],cli->nodeid[1],cli->nodeid[2],cli->nodeid[3],cli->nodeid[4],cli->nodeid[5],cli->nodeid[6],cli->nodeid[7]);
	else strcpy( cell[1],"CCcam"); 
	// [2] IP
	{
		char *p = getcountrycodebyip(cli->ip);
		if (p) sprintf( cell[2],"<img src='/flag_%s.gif' title='%s'> %s", p, getcountryname(p), (char*)ip2string(cli->ip) );
		else sprintf( cell[2],"%s",(char*)ip2string(cli->ip) );
	}
	// [3] CONNECTED / [12] estado
	if (cli->connection.status>0) {
		if (cli->ecm.busy) strcpy( cell[12],"busy"); else strcpy( cell[12],"online");
		d = (ticks-cli->connection.time)/1000;
		http_age_str(d, cell[3], 2048);
	}
	else {
		strcpy( cell[12], "offline" );
		if (cli->flags&FLAG_DELETE) sprintf( cell[3],"Removed");
		else if (cli->flags&FLAG_EXPIRED) sprintf( cell[3],"Expired");
		else if (cli->flags&FLAG_DISABLE) sprintf( cell[3],"Disabled");
		else sprintf( cell[3],"offline");
	}
#ifdef EXPIREDATE
	if (cli->enddate.tm_year) {
		sprintf( temp,"<br><span class='muted'>Expire: %d-%02d-%02d</span>", 1900+cli->enddate.tm_year, cli->enddate.tm_mon+1, cli->enddate.tm_mday);
		strcat( cell[3], temp );
	}
#endif
	// [4] LOGINS (tooltip com o detalhe)
	sprintf( cell[4], "<span title='Successful: %d | Aborted: %d | Total Zap: %d | Freeze: %d'>%d</span>", cli->nblogin, cli->nbloginerror, cli->zap, cli->freeze, cli->nblogin );
	// [5] ECM TOTAL / [6] ACCEPTED / [7] OK
	sprintf( cell[5], "%d", cli->ecmnb);
	int ecmaccepted = cli->ecmnb-cli->ecmdenied;
	getstatcell( ecmaccepted, cli->ecmnb, cell[6]);
	getstatcell( cli->ecmok, ecmaccepted, cell[7]);
	// [8] ECM TIME
	if (cli->ecmok) sprintf( cell[8],"%d ms",(cli->ecmoktime/cli->ecmok) ); else sprintf( cell[8],"-- ms");
	// [9] CHANNEL NAME / [10] CAID:IDENT
	if ( cli->connection.status<=0 && cli->connection.lastseen) {
		d = (ticks-cli->connection.lastseen)/1000;
		http_age_str(d, temp, sizeof(temp)); sprintf( cell[9], "Last Seen %s", temp);
		strcpy( cell[10], " ");
	}
	else if ( cli->lastecm.caid ) {
		if (cli->lastecm.status) sprintf( cell[9],"<span class=success>%s</span>", getchname(cli->lastecm.caid, cli->lastecm.prov, cli->lastecm.sid));
		else sprintf( cell[9],"<span class=failed>%s</span>", getchname(cli->lastecm.caid, cli->lastecm.prov, cli->lastecm.sid));
		sprintf( cell[10], "<span class='muted'>%04x:%06x:%04x</span>", cli->lastecm.caid, cli->lastecm.prov, cli->lastecm.sid );
	}
	else { strcpy( cell[9], " "); strcpy( cell[10], " "); }
	// [11] ACTIONS
	strcpy( cell[11], "<span style='display:inline-flex;gap:2px;white-space:nowrap;'>");
	if ( !(cli->flags&(FLAG_DELETE|FLAG_EXPIRED)) ) {
		if (cli->flags&FLAG_DISABLE) {
			sprintf( temp," <span class='icobtn on' title='Enable' onclick=\"imgrequest('/cccamclient?action=enable&id=%d',this);setTimeout('updateDiv()',600)\">ON</span>",cli->id);
			strcat( cell[11], temp );
		}
		else {
			sprintf( temp," <span class='icobtn off' title='Disable' onclick=\"imgrequest('/cccamclient?action=disable&id=%d',this);setTimeout('updateDiv()',600)\">OFF</span>",cli->id);
			strcat( cell[11], temp );
		}
	}
	sprintf( temp," <span class='icobtn del' title='Delete this entry from Clients.cfg' onclick=\"if(confirm('Delete user %s from the config file?')) imgrequest('/cccamclient?id=%d&action=delete',this);setTimeout('updateDiv()',900)\">DEL</span>",cli->user,cli->id);
	strcat( cell[11], temp );
	sprintf( temp," <span class='icobtn ed' title='Edit line (popup)' onclick=\"leOpen('f',%d)\">Edit</span>",cli->id);
	strcat( cell[11], temp );
	strcat( cell[11], "</span>");
}

int total_cccam_servers()
{
	int count=0;
	struct cccam_server_data *srv = cfg.cccam.server;
	while (srv) {
		count++;
		srv = srv->next;
	}
	return count;
}	


void http_send_cccam(int sock, http_request *req)
{
	char http_buf[2048];
	struct tcp_buffer_data tcpbuf;
	char cell[13][2048];

	// Get Params
	char *str_action = isset_get( req, "action");
	char *str_list = isset_get( req, "list");
	char *str_id = isset_get( req, "id"); // CCcam server ID
	char *str_clid = isset_get( req, "clid"); // Client ID
	char *str_clname = isset_get( req, "clname"); // Client NAME
	// Param 'action'
	int get_action;
	if (str_action) {
		if (!strcmp(str_action,"div")) get_action = ACTION_DIV;
		else if (!strcmp(str_action,"row")) get_action = ACTION_ROW;
		else if (!strcmp(str_action,"xml")) get_action = ACTION_XML; // Get Clients info in xml
        else if (!strcmp(str_action,"json")) get_action = ACTION_JSON; // Get Clients info in xml
		else if (!strcmp(str_action,"disable")) get_action = ACTION_DISABLE;
		else if (!strcmp(str_action,"enable")) get_action = ACTION_ENABLE;
		else if (!strcmp(str_action,"status")) get_action = ACTION_STATUS;
		else if (!strcmp(str_action,"debug")) get_action = ACTION_DEBUG;
		else if (!strcmp(str_action,"dbginfo")) get_action = ACTION_DEBUG;
		else str_action = NULL;
	}
	if (!str_action) { str_action = "page"; get_action = ACTION_PAGE; }

	/////////////////////////////////////////////

	if (get_action==ACTION_ROW) {
		// Check for XML ROW
		struct cc_client_data *cli = NULL;
		if (str_clid) {
			cli = getcccamclientbyid( atoi(str_clid) );
			if (!cli) return;
		}

		else {
			if (str_id && str_clname) {
				struct cccam_server_data *cccam = getcccamserverbyid( atoi(str_id) );
				if (!cccam) return;
				cli = getcccamclientbyname( cccam, str_clname );
				if (!cli) return;
			}
			else return;
		}

		// Send XML CELLS
		getcccamcells(cli,cell);
		int i; for(i=0; i<10; i++) xmlescape( cell[i] );
		char buf[5000] = "";
		snprintf( buf, sizeof(buf), "<cccam>\n<c0>%s</c0>\n<c1>%s</c1>\n<c2>%s</c2>\n<c3>%s</c3>\n<c4>%s</c4>\n<c5>%s</c5>\n<c6>%s</c6>\n<c7>%s</c7>\n<c8>%s</c8>\n<c9>%s</c9>\n<c10>%s</c10>\n<c11>%s</c11>\n<c12>%s</c12>\n</cccam>\n",cell[0],cell[1],cell[2],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11],cell[12] );
		http_send_xml( sock, req, buf, strlen(buf));
		return;
	}			
	else if (get_action==ACTION_XML) {
		struct cccam_server_data *cccam = NULL;
		if (str_id) cccam = getcccamserverbyid( atoi(str_id) );
		tcp_init(&tcpbuf);
		tcp_writestr(&tcpbuf, sock, "HTTP/1.1 200 OK\r\nAccept-Ranges: bytes\r\nCache-Control: no-cache, no-store, must-revalidate\r\nConnection: close\r\nContent-Type: application/xml\r\n\r\n");

		tcp_writestr(&tcpbuf, sock, "<multics>");

		struct cccam_server_data *srv;
		if (cccam) srv = cccam; else srv = cfg.cccam.server;
		while (srv) {
			tcp_writestr(&tcpbuf, sock, "\n<cccam>");
			sprintf(http_buf, "<id>%d</id>", srv->id); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			sprintf(http_buf, "<port>%d</port>", srv->port); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			sprintf(http_buf, "<status>%d</status>", (srv->handle>0) ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			uint32_t ticks = GetTickCount();
			struct cc_client_data *cli = srv->client;
			while (cli) {
				tcp_writestr(&tcpbuf, sock, "<user>");
				sprintf(http_buf, "<name>%s</name>", cli->user); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				if (cli->connection.status>0) {
					tcp_writestr(&tcpbuf, sock, "<status>1</status>");
					sprintf( http_buf,"<ip>%s</ip>", (char*)ip2string(cli->ip) ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					char *p = getcountrycodebyip(cli->ip);
					if (p) sprintf(http_buf, "<country>%s</country>", p); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					uint32_t d = (ticks - cli->connection.time)/1000;
					sprintf(http_buf, "<connected>%02dd %02d:%02d:%02d</connected>", d/(3600*24), (d/3600)%24, (d/60)%60, d%60); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				}
				else {
					sprintf(http_buf, "<status>%d</status>",cli->flags&0x0E);
					tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				}
				tcp_writestr(&tcpbuf, sock, "</user>");
				cli = cli->next;
			}
			tcp_writestr(&tcpbuf, sock, "\n</cccam>");

			if (cccam) break; else srv = srv->next;
		}
		tcp_writestr(&tcpbuf, sock, "\n</multics>");
		tcp_flush(&tcpbuf, sock);
		return;
	}
    else if (get_action==ACTION_JSON) {
		struct cccam_server_data *cccam = NULL;
		if (str_id) cccam = getcccamserverbyid( atoi(str_id) );
		tcp_init(&tcpbuf);
		tcp_writestr(&tcpbuf, sock, "HTTP/1.1 200 OK\r\nAccept-Ranges: bytes\r\nCache-Control: no-cache, no-store, must-revalidate\r\nConnection: close\r\nContent-Type: application/json\r\n\r\n");

		tcp_writestr(&tcpbuf, sock, "[");

		struct cccam_server_data *srv;
		if (cccam) srv = cccam; else srv = cfg.cccam.server;
		while (srv) {
			tcp_writestr(&tcpbuf, sock, "{");
			sprintf(http_buf, "\"id\": %d,", srv->id); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			sprintf(http_buf, "\"port\": %d,", srv->port); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			sprintf(http_buf, "\"status\": %d,", (srv->handle>0) ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			tcp_writestr(&tcpbuf, sock, "\"users\": [");
            uint32_t ticks = GetTickCount();
			struct cc_client_data *cli = srv->client;
			while (cli) {
				sprintf(http_buf, "{\"name\": \"%s\",", cli->user); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				if (cli->connection.status>0) {
					tcp_writestr(&tcpbuf, sock, "\"status\": 1,");
					sprintf( http_buf,"\"ip\": \"%s\",", (char*)ip2string(cli->ip) ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					char *p = getcountrycodebyip(cli->ip);
					if (p) sprintf(http_buf, "\"country\": \"%s\",", p); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					uint32_t d = (ticks - cli->connection.time)/1000;
                sprintf(http_buf, "\"connected\": %d}", d); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				}
				else {
                sprintf(http_buf, "\"status\": %d}",cli->flags&0x0E);
					tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				}
                cli = cli->next;
                if (cli) tcp_writestr(&tcpbuf, sock, ",");
				
			}
            tcp_writestr(&tcpbuf, sock, "]");

			if (cccam) break; else srv = srv->next;
		}
    tcp_writestr(&tcpbuf, sock, "}]");
		tcp_flush(&tcpbuf, sock);
		return;
	}
    
	// Param 'id'
	int get_id = 0;
	if (str_id)	get_id = atoi(str_id);
	// Param 'list'
	int get_list = LIST_ALL;
	if (str_list) {
		if (!strcmp(str_list,"connected")) get_list = LIST_CONNECTED;
		else if (!strcmp(str_list,"all")) get_list = LIST_ALL;
		else str_list = NULL;
	}
	if (!str_list) str_list = "all";
	//
	struct cccam_server_data *cccam = NULL;
	if (get_id) {
		cccam = getcccamserverbyid(get_id);
		if (!cccam) { http_send_redirect(sock, "/cccam"); return; }
	}

	tcp_init(&tcpbuf);
	tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok) );
	if (get_action==ACTION_PAGE) {
		tcp_write(&tcpbuf, sock, http_html, strlen(http_html) );
		tcp_write(&tcpbuf, sock, http_head, strlen(http_head) );
		sprintf( http_buf, html_title, cfg.http.title, "CCcam"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_write(&tcpbuf, sock, http_link, strlen(http_link) );
		tcp_write(&tcpbuf, sock, http_style, strlen(http_style) );
		// JS
        tcp_write(&tcpbuf, sock, http_javascript, strlen(http_javascript) );
		tcp_writestr(&tcpbuf, sock, "\n<script type='text/javascript'>");
		// ACTIONS REQUEST
		tcp_writestr(&tcpbuf, sock, "\nfunction imgrequest( url, el )\n{\n	var httpRequest;\n	try { httpRequest = new XMLHttpRequest(); }\n	catch (trymicrosoft) { try { httpRequest = new ActiveXObject('Msxml2.XMLHTTP'); } catch (oldermicrosoft) { try { httpRequest = new ActiveXObject('Microsoft.XMLHTTP'); } catch(failed) { httpRequest = false; } } }\n	if (!httpRequest) { alert('Your browser does not support Ajax.'); return false; }\n	if ( typeof(el)!='undefined' ) {\n		el.onclick = null;\n		el.style.opacity = '0.7';\n		httpRequest.onreadystatechange = function()\n		{\n			if (httpRequest.readyState == 4) if (httpRequest.status == 200) el.style.opacity = '0.3';\n		}\n	}\n	httpRequest.open('GET', url, true);\n	httpRequest.send(null);\n}\n");
		// UPD ROW
		tcp_writestr(&tcpbuf, sock, "\nfunction xmlupdateRow( xmlDoc, id )\n{\n	var row = document.getElementById(id);\n	if (!row) return;\n	for (var ci=0; ci<12; ci++) {\n		var el = xmlDoc.getElementsByTagName('c'+ci)[0];\n		if (el && el.childNodes[0]) row.cells.item(ci).innerHTML = el.childNodes[0].nodeValue;\n	}\n}\n");
		char url[256];
		sprintf( url, "'/cccam?action=row&clid='+idx");
		sprintf( http_buf, HTTP_UPDATE_ROW, url);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		// UPD DIV
		sprintf( url, "/cccam?action=div&id=%d&list=%s", get_id, str_list);
		sprintf( http_buf, HTTP_UPDATE_DIV, cfg.http.autorefresh*1000, url);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		//
		tcp_writestr(&tcpbuf, sock, "\nfunction start()\n{\n	setautorefresh(autorefresh);\n}");
		tcp_writestr(&tcpbuf, sock, "\n</script>\n");
		tcp_write(&tcpbuf, sock, http_head_, strlen(http_head_) );
		tcp_writestr(&tcpbuf, sock, "<body onload=\"start();\">");
		tcp_write_menu(&tcpbuf, sock,PAGE_CCCAM);
		// Info do servico local (v1.51)
		{
			http_service_open(&tcpbuf, sock, "CCcam Server (servico local)");
			struct cccam_server_data *box = cfg.cccam.server;
			while ( box ) {
				int btotal, bconnected, bactive;
				cccam_clients( box, &btotal, &bconnected, &bactive );
				char nodeid[64];
				sprintf( nodeid, "%02x%02x%02x%02x%02x%02x%02x%02x", cfg.nodeid[0], cfg.nodeid[1], cfg.nodeid[2], cfg.nodeid[3], cfg.nodeid[4], cfg.nodeid[5], cfg.nodeid[6], cfg.nodeid[7]);
				char name[64];
				sprintf( name, "CCcam %d", box->id);
				http_service_row(&tcpbuf, sock, name, cfg.cccam.version, nodeid, box->port,
					IS_DISABLED(box->flags)?1:0, box->handle>0, btotal);
				box = box->next;
			}
			http_service_close(&tcpbuf, sock);
		}
		// DIV
		tcp_writestr(&tcpbuf, sock, "\n<div id='mainDiv'>");
	}

	tcp_writestr(&tcpbuf, sock, "<select style=\"width:200px;\" onchange=\"parent.location.href='/cccam?id='+this.value\">");
	sprintf( http_buf, "<option value=0>ALL (%d)</option>", total_cccam_servers());
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	struct cccam_server_data *tmp = cfg.cccam.server;
	while (tmp) {
		if (get_id==tmp->id) sprintf( http_buf, "<option value=%d selected>[%d] CCcam %d</option>",tmp->id,tmp->port, tmp->id );
		else sprintf( http_buf, "<option value=%d>[%d] CCcam %d</option>",tmp->id,tmp->port, tmp->id );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tmp = tmp->next;
	}
	tcp_writestr(&tcpbuf, sock, "</select> ");
	//
	int total, connected, active;
	if (cccam) cccam_clients( cccam, &total, &connected, &active ); else total_cccam_clients( &cfg, &total, &connected, &active );
	char *class1 = "button"; char *class2 = "sbutton";
	char *class;
	if (get_list==LIST_ACTIVE) class = class2; else class = class1;
	sprintf( http_buf, "<input type=button class=%s onclick=\"parent.location='/cccam?id=%d&amp;list=active'\" value='Active Clients (%d)'>", class, get_id, active);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	if (get_list==LIST_CONNECTED) class = class2; else class = class1;
	sprintf( http_buf, " <input type=button class=%s onclick=\"parent.location='/cccam?id=%d&amp;list=connected'\" value='Connected Clients (%d)'>", class, get_id, connected);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	if (get_list==LIST_ALL) class = class2; else class = class1;
	sprintf( http_buf, " <input type=button class=%s onclick=\"parent.location='/cccam?id=%d&amp;list=all'\" value='All Clients (%d)'>", class, get_id, total);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	//
	if (get_id) { // One Server Selected
		// Table
		sprintf( http_buf, "\n<table class=maintable width=100%%><tr><th>Client</th><th>Protocolo</th><th>IP</th><th>Connected</th><th>Logins</th><th>ECM Total</th><th>ECM Accepted</th><th>ECM OK</th><th>ECM Time</th><th>Channel Name</th><th>CAID : IDENT : SID</th><th style='width:110px;min-width:110px;'>Actions</th></tr>");
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		struct cc_client_data *cli = cccam->client;
		int alt=0;
		if (get_list==LIST_ACTIVE) {
			while (cli) {
				if ( (cli->connection.status>0)&&((GetTickCount()-cli->lastecmtime) < 20000) ) {
					if (alt==1) alt=2; else alt=1;
					getcccamcells(cli,cell);
					snprintf( http_buf, sizeof(http_buf),"\n<tr id=\"Row%d\" class=\"alt%d row-%s\" onMouseOver='setupdateRow(%d)' onMouseOut='setupdateRow(0)'> <td>%s</td><td>%s</td><td>%s</td><td class=\"%s\">%s</td><td align=center>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td>%s</td></tr>\n",cli->id,alt,cell[12],cli->id,cell[0],cell[1],cell[2],cell[12],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11]);
					tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				}
				cli = cli->next;
			}
		}
		else if (get_list==LIST_CONNECTED) {
			while (cli) {
				if (cli->connection.status>0) {
					if (alt==1) alt=2; else alt=1;
					getcccamcells(cli,cell);
					snprintf( http_buf, sizeof(http_buf),"\n<tr id=\"Row%d\" class=\"alt%d row-%s\" onMouseOver='setupdateRow(%d)' onMouseOut='setupdateRow(0)'> <td>%s</td><td>%s</td><td>%s</td><td class=\"%s\">%s</td><td align=center>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td>%s</td></tr>\n",cli->id,alt,cell[12],cli->id,cell[0],cell[1],cell[2],cell[12],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11]);
					tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				}
				cli = cli->next;
			}
		}
		else { // ALL
			while (cli) {
				if (alt==1) alt=2; else alt=1;
				getcccamcells(cli,cell);
				snprintf( http_buf, sizeof(http_buf),"\n<tr id=\"Row%d\" class=\"alt%d row-%s\" onMouseOver='setupdateRow(%d)' onMouseOut='setupdateRow(0)'> <td>%s</td><td>%s</td><td>%s</td><td class=\"%s\">%s</td><td align=center>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td>%s</td></tr>\n",cli->id,alt,cell[12],cli->id,cell[0],cell[1],cell[2],cell[12],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11]);
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				cli = cli->next;
			}
		}
		sprintf( http_buf, "\n</table>");
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}

	else {
		// Table
		tcp_writestr(&tcpbuf,sock, "\n<table class=maintable width=100%>");
		tcp_writestr(&tcpbuf,sock, "\n<tr><th>Client</th><th>Protocolo</th><th>IP</th><th>Connected</th><th>Logins</th><th>ECM Total</th><th>ECM Accepted</th><th>ECM OK</th><th>ECM Time</th><th>Channel Name</th><th>CAID : IDENT : SID</th><th style='width:110px;min-width:110px;'>Actions</th></tr>");
		int alt=0;
		cccam = cfg.cccam.server;
		while (cccam) {
			int total, connected, active;
			cccam_clients( cccam, &total, &connected, &active );
			if ( (get_list==LIST_ACTIVE) && active ) {
				snprintf( http_buf, sizeof(http_buf),"\n<tr><td class=alt3 colspan=16> CCcam %d (%d)</td></tr>", cccam->id, active); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				struct cc_client_data *cli = cccam->client;
				while (cli) {
					if ( (cli->connection.status>0)&&((GetTickCount()-cli->lastecmtime) < 20000) ) {
						if (alt==1) alt=2; else alt=1;
						getcccamcells(cli,cell);
						snprintf( http_buf, sizeof(http_buf),"\n<tr id=\"Row%d\" class=\"alt%d row-%s\" onMouseOver='setupdateRow(%d)' onMouseOut='setupdateRow(0)'> <td>%s</td><td>%s</td><td>%s</td><td class=\"%s\">%s</td><td align=center>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td>%s</td></tr>\n",cli->id,alt,cell[12],cli->id,cell[0],cell[1],cell[2],cell[12],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11]);
						tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					}
					cli = cli->next;
				}
			}
			else if ( (get_list==LIST_ALL) && total ) {
				snprintf( http_buf, sizeof(http_buf),"\n<tr><td class=alt3 colspan=16> CCcam %d (%d)</td></tr>", cccam->id, total); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				struct cc_client_data *cli = cccam->client;
				while (cli) {
					if (alt==1) alt=2; else alt=1;
					getcccamcells(cli,cell);
					snprintf( http_buf, sizeof(http_buf),"\n<tr id=\"Row%d\" class=\"alt%d row-%s\" onMouseOver='setupdateRow(%d)' onMouseOut='setupdateRow(0)'> <td>%s</td><td>%s</td><td>%s</td><td class=\"%s\">%s</td><td align=center>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td>%s</td></tr>\n",cli->id,alt,cell[12],cli->id,cell[0],cell[1],cell[2],cell[12],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11]);
					tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					cli = cli->next;
				}
			}
			else if ( (get_list==LIST_CONNECTED) && connected ) {
				snprintf( http_buf, sizeof(http_buf),"\n<tr><td class=alt3 colspan=16> CCcam %d (%d)</td></tr>", cccam->id, connected); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				struct cc_client_data *cli = cccam->client;
				while (cli) {
					if (cli->connection.status>0) {
						if (alt==1) alt=2; else alt=1;
						getcccamcells(cli,cell);
						snprintf( http_buf, sizeof(http_buf),"\n<tr id=\"Row%d\" class=\"alt%d row-%s\" onMouseOver='setupdateRow(%d)' onMouseOut='setupdateRow(0)'> <td>%s</td><td>%s</td><td>%s</td><td class=\"%s\">%s</td><td align=center>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td>%s</td></tr>\n",cli->id,alt,cell[12],cli->id,cell[0],cell[1],cell[2],cell[12],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11]);
						tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					}
					cli = cli->next;
				}
			}
			cccam = cccam->next;
		}
		sprintf( http_buf, "</table>");
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
	if (get_action==ACTION_PAGE) {
		tcp_writestr(&tcpbuf, sock, "</div>");
		tcp_writestr(&tcpbuf, sock, "</body></html>");
	}

	tcp_flush(&tcpbuf, sock);
}






































#endif

#ifdef CACHEEX

void cacheex_server_cells(struct server_data *srv, char cell[17][2048], int off )
{
	char temp[2048];
	unsigned int ticks = GetTickCount();
	unsigned int d;
	int i;
	for (i=0; i<17; i++) cell[i][0] = 0;
	// [0] CLIENT (nome do reader)
	sprintf( cell[0],"%s", srv->name[0]?srv->name:(srv->host? (char*)srv->host->name : "-"));
	// [1] IP
	{
		char *p = getcountrycodebyip(srv->host?srv->host->ip:0);
		if (p) sprintf( cell[1],"<img src='/flag_%s.gif' title='%s'> %s", p, getcountryname(p), (char*)ip2string(srv->host?srv->host->ip:0) ); else sprintf( cell[1],"%s",(char*)ip2string(srv->host?srv->host->ip:0) );
	}
	// [2] MODE
	sprintf( cell[2], "mode %d", srv->cacheex_mode);
	// [3] PROTOCOL
	if (srv->type==TYPE_CCCAM) strcpy( cell[3], "CCcam");
	else if (srv->type==TYPE_CS378X) strcpy( cell[3], "Cs378x");
	else if (srv->type==TYPE_CAMD35) strcpy( cell[3], "Camd35");
	else strcpy( cell[3], "?");
	// [4] NODE ID
	sprintf( cell[4],"%02x%02x%02x%02x%02x%02x%02x%02x", srv->nodeid[0],srv->nodeid[1],srv->nodeid[2],srv->nodeid[3],srv->nodeid[4],srv->nodeid[5],srv->nodeid[6],srv->nodeid[7]);
	// [5] CONNECTED / [16] estado
	if (srv->connection.status>0) {
		strcpy( cell[16],"online");
		d = (ticks-srv->connection.time)/1000;
		http_age_str(d, cell[5], 2048);
	}
	else {
		strcpy( cell[16],"offline");
		if (srv->flags&FLAG_DELETE) sprintf( cell[5],"Removed");
		else if (srv->flags&FLAG_EXPIRED) sprintf( cell[5],"Expired");
		else if (srv->flags&FLAG_DISABLE) sprintf( cell[5],"Disabled");
		else sprintf( cell[5],"offline");
	}
	// [6] PUSH TOTAL / [7] CW PUSH LOCAL / [8] CW PUSH PEERS
	sprintf( cell[6], "%d",srv->cacheex.push[0]);
	sprintf( cell[7], "%d",srv->cacheex.push[1]);
	sprintf( cell[8], "%d",srv->cacheex.push[2]);
	// [9] GOT / [10] HITS
	sprintf( cell[9], "%d",srv->cacheex.got[0]);
	sprintf( cell[10], "%d",srv->cacheex.hits);
	// [11] ECM TIME
	if (srv->ecmok) sprintf( cell[11],"%d ms",(srv->ecmoktime/srv->ecmok) ); else sprintf( cell[11],"-- ms");
	// [12] LAST CW / [13] LAST CHANNEL / [14] CAID:PROVID:SID
	if (srv->cacheex.lastcaid) {
		sprintf( cell[12], "%dms", srv->cacheex.lastdecodetime );
		sprintf( cell[13],"%s", getchname(srv->cacheex.lastcaid, srv->cacheex.lastprov, srv->cacheex.lastsid) );
		sprintf( cell[14], "<span class='muted'>%04x:%06x:%04x</span>", srv->cacheex.lastcaid, srv->cacheex.lastprov, srv->cacheex.lastsid );
	}
	else { strcpy( cell[12], " "); strcpy( cell[13], " "); strcpy( cell[14], " "); }
	// [15] ACTIONS
	strcpy( cell[15], "<span style='display:inline-flex;gap:2px;white-space:nowrap;'>");
	if (srv->flags&FLAG_DISABLE) {
		sprintf( temp," <span class='icobtn on' title='Enable' onclick=\"imgrequest('/cacheex?action=enable&id=%d',this);setTimeout('updateDiv()',600)\">ON</span>",srv->id+off);
	}
	else {
		sprintf( temp," <span class='icobtn off' title='Disable' onclick=\"imgrequest('/cacheex?action=disable&id=%d',this);setTimeout('updateDiv()',600)\">OFF</span>",srv->id+off);
	}
	strcat( cell[15], temp );
	sprintf( temp," <span class='icobtn del' title='Delete this entry from the config file' onclick=\"if(confirm('Delete reader %s from the config file?')) imgrequest('/cacheex?action=delete&id=%d',this);setTimeout('updateDiv()',900)\">DEL</span>",srv->name[0]?srv->name:"?",srv->id+off);
	strcat( cell[15], temp );
	strcat( cell[15], "</span>");
}

void cacheex_cccamclient_cells(struct cc_client_data *cli, char cell[17][2048], int off)
{
	char temp[2048];
	unsigned int ticks = GetTickCount();
	unsigned int d;
	int i;
	for (i=0; i<17; i++) cell[i][0] = 0;
	if (!cli->cacheex_mode) return;
	// [0] CLIENT
	sprintf( cell[0],"%s", cli->realname?cli->realname:cli->user);
	// [1] IP
	{
		char *p = getcountrycodebyip(cli->ip);
		if (p) sprintf( cell[1],"<img src='/flag_%s.gif' title='%s'> %s", p, getcountryname(p), (char*)ip2string(cli->ip) ); else sprintf( cell[1],"%s",(char*)ip2string(cli->ip) );
	}
	// [2] MODE
	sprintf( cell[2], "mode %d", cli->cacheex_mode);
	// [3] PROTOCOL
	if (strlen(cli->version)) sprintf( cell[3], "CCcam %s", cli->version);
	else strcpy( cell[3], "CCcam");
	// [4] NODE ID
	sprintf( cell[4],"%02x%02x%02x%02x%02x%02x%02x%02x", cli->nodeid[0],cli->nodeid[1],cli->nodeid[2],cli->nodeid[3],cli->nodeid[4],cli->nodeid[5],cli->nodeid[6],cli->nodeid[7]);
	// [5] CONNECTED / [16] estado
	if (cli->connection.status>0) {
		strcpy( cell[16],"online");
		d = (ticks-cli->connection.time)/1000;
		http_age_str(d, cell[5], 2048);
	}
	else {
		strcpy( cell[16], "offline" );
		if (cli->flags&FLAG_DELETE) sprintf( cell[5],"Removed");
		else if (cli->flags&FLAG_EXPIRED) sprintf( cell[5],"Expired");
		else if (cli->flags&FLAG_DISABLE) sprintf( cell[5],"Disabled");
		else sprintf( cell[5],"offline");
	}
	// [6] PUSH TOTAL / [7] CW PUSH LOCAL / [8] CW PUSH PEERS
	sprintf( cell[6], "%d", cli->cacheex.push[0]);
	sprintf( cell[7], "%d", cli->cacheex.push[1]);
	sprintf( cell[8], "%d", cli->cacheex.push[2]);
	// [9] GOT / [10] HITS
	sprintf( cell[9], "%d", cli->cacheex.got[0]);
	sprintf( cell[10], "%d", cli->cacheex.hits);
	// [11] ECM TIME
	if (cli->ecmok) sprintf( cell[11],"%d ms",(cli->ecmoktime/cli->ecmok) ); else sprintf( cell[11],"-- ms");
	// [12] LAST CW / [13] LAST CHANNEL / [14] CAID:PROVID:SID
	if (cli->cacheex.lastcaid) {
		sprintf( cell[12], "%dms", cli->cacheex.lastdecodetime );
		sprintf( cell[13],"%s", getchname(cli->cacheex.lastcaid, cli->cacheex.lastprov, cli->cacheex.lastsid) );
		sprintf( cell[14], "<span class='muted'>%04x:%06x:%04x</span>", cli->cacheex.lastcaid, cli->cacheex.lastprov, cli->cacheex.lastsid );
	}
	else { strcpy( cell[12], " "); strcpy( cell[13], " "); strcpy( cell[14], " "); }
	// [15] ACTIONS
	strcpy( cell[15], "<span style='display:inline-flex;gap:2px;white-space:nowrap;'>");
	if (cli->flags&FLAG_DISABLE) {
		sprintf( temp," <span class='icobtn on' title='Enable' onclick=\"imgrequest('/cacheex?action=enable&id=%d',this);setTimeout('updateDiv()',600)\">ON</span>",cli->id+off);
	}
	else {
		sprintf( temp," <span class='icobtn off' title='Disable' onclick=\"imgrequest('/cacheex?action=disable&id=%d',this);setTimeout('updateDiv()',600)\">OFF</span>",cli->id+off);
	}
	strcat( cell[15], temp );
	sprintf( temp," <span class='icobtn del' title='Delete this entry from the config file' onclick=\"if(confirm('Delete user %s from the config file?')) imgrequest('/cacheex?action=delete&id=%d',this);setTimeout('updateDiv()',900)\">DEL</span>",cli->user,cli->id+off);
	strcat( cell[15], temp );
	strcat( cell[15], "</span>");
}

void http_send_cacheex(int sock, http_request *req)
{
	char http_buf[4096];
	struct tcp_buffer_data tcpbuf;
	char cell[17][2048];

	// Get Params
	char *str_action = isset_get( req, "action");
	// Param 'action'
	int get_action;
	if (str_action) {
		if (!strcmp(str_action,"div")) get_action = ACTION_DIV;
		else if (!strcmp(str_action,"disable")) get_action = ACTION_DISABLE;
		else if (!strcmp(str_action,"enable")) get_action = ACTION_ENABLE;
		else if (!strcmp(str_action,"delete")) get_action = ACTION_DELETE; // v1.51
		else if (!strcmp(str_action,"dbginfo")) get_action = 8;
		else str_action = NULL;
	}
	if (!str_action) { str_action = "page"; get_action = ACTION_PAGE; }

	// OFF/ON/DBG por linha (id codificado: 1=cccam, 4=server)
	if ( (get_action==ACTION_DISABLE)||(get_action==ACTION_ENABLE)||(get_action==ACTION_DELETE)||(get_action==8) ) {
		char dbg[1024] = "";
		char *sid = isset_get( req, "id");
		if (sid) {
			int enc = atoi(sid);
			int kind = enc>>16;
			int iid = enc&0xffff;
			int on = (get_action==ACTION_ENABLE);
			if (kind==4) {
				struct server_data *srv = cfg.cacheexserver;
				while (srv) { if (!(srv->flags&FLAG_DELETE) && srv->id==iid) break; srv=srv->next; }
				if (srv) {
					if (get_action==8)
						sprintf( dbg, "<div class='dbginfo'><b>%s:%d</b> (id %d) | Mode: %d | Status: %s<br>Push: %d | Got: %d | Hits: %d | Last ch: %04x:%06x:%04x (%dms)</div>",
							srv->host->name, srv->port, srv->id, srv->cacheex_mode,
							(srv->flags&FLAG_DISABLE)?"DISABLED":"ENABLED",
							srv->cacheex.push[0], srv->cacheex.got[0], srv->cacheex.hits,
							srv->cacheex.lastcaid, srv->cacheex.lastprov, srv->cacheex.lastsid, srv->cacheex.lastdecodetime);
					else if (get_action==ACTION_DELETE) {
						// v1.51: remove a linha do Servers.cfg (CS378X/CAMD35 SERVER)
						srv->flags |= (FLAG_DELETE|FLAG_DISABLE);
						if (srv->connection.status>0) disconnect_srv(srv);
						{
							char match[160];
							snprintf( match, sizeof(match), "%s %d", srv->host? (char*)srv->host->name : "", srv->port); // seguranca: nunca excede match[160]
							config_line_edit("Servers.cfg", match, 2);
						}
					}
					else { if (on) srv->flags &= ~FLAG_DISABLE; else srv->flags |= FLAG_DISABLE; }
				}
			}
			else if (kind==1) {
				struct cccam_server_data *cc = cfg.cccam.server;
				struct cc_client_data *cli = NULL;
				while (cc && !cli) {
					struct cc_client_data *c = cc->cacheexclient;
					while (c) { if (c->id==iid) { cli=c; break; } c=c->next; }
					cc = cc->next;
				}
				if (cli) {
					if (get_action==8)
						sprintf( dbg, "<div class='dbginfo'><b>%s</b> (id %d) | Mode: %d | Status: %s<br>Push: %d | Got: %d | Hits: %d | Last ch: %04x:%06x:%04x (%dms)</div>",
							cli->user, cli->id, cli->cacheex_mode,
							(cli->flags&FLAG_DISABLE)?"DISABLED":"ENABLED",
							cli->cacheex.push[0], cli->cacheex.got[0], cli->cacheex.hits,
							cli->cacheex.lastcaid, cli->cacheex.lastprov, cli->cacheex.lastsid, cli->cacheex.lastdecodetime);
					else if (get_action==ACTION_DELETE) {
						// v1.51: remove a F-line do Clients.cfg
						cli->flags |= (FLAG_DELETE|FLAG_DISABLE);
						if (cli->connection.status>0) cc_disconnect_cli(cli);
						{
							char match[192];
							sprintf( match, "F: %s", cli->user);
							config_line_edit("Clients.cfg", match, 2);
						}
					}
					else { if (on) cli->flags &= ~FLAG_DISABLE; else cli->flags |= FLAG_DISABLE; }
				}
			}
		}
		if (get_action==8) http_send_text(sock, dbg);
		else http_send_ok(sock);
		return;
	}

	char *id = isset_get( req, "id");
	if (id) {
		int i = atoi(id);
		if ( (i>>16)==1 ) { // CCcam Clients
			struct cccam_server_data *cccam = cfg.cccam.server;
			while (cccam) {
				if (!(cccam->flags&FLAG_DELETE)) {
					struct cc_client_data *cli = cccam->cacheexclient;
					while (cli) {
						if ( !(cli->flags&FLAG_DELETE) && cli->id==(i&0xffff) ) {
			                cacheex_cccamclient_cells(cli,cell,0x10000);
			                for(i=0; i<17; i++) xmlescape( cell[i] );
			                char xmlbuf[9000] = "";
				                snprintf( xmlbuf, sizeof(xmlbuf), "<cacheex>\n<c0>%s</c0>\n<c1>%s</c1>\n<c2>%s</c2>\n<c3>%s</c3>\n<c4>%s</c4>\n<c5>%s</c5>\n<c6>%s</c6>\n<c7>%s</c7>\n<c8>%s</c8>\n<c9>%s</c9>\n<c10>%s</c10>\n<c11>%s</c11>\n<c12>%s</c12>\n<c13>%s</c13>\n<c14>%s</c14>\n<c15>%s</c15>\n<c16>%s</c16>\n</cacheex>\n",cell[0],cell[1],cell[2],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11],cell[12],cell[13],cell[14],cell[15],cell[16] );
			                http_send_xml( sock, req, xmlbuf, strlen(xmlbuf));
							return;
						}
						cli = cli->next;
					}
				}
				cccam = cccam->next;
			}
		}
		else if ( (i>>16)==4 ) { // Server
			struct server_data *srv = cfg.cacheexserver;
			while (srv) {
				if ( !(srv->flags&FLAG_DELETE) && srv->id==(i&0xffff) ) {
					cacheex_server_cells(srv,cell,0x40000);
					for(i=0; i<17; i++) xmlescape( cell[i] );
					char xmlbuf[9000] = "";
				                snprintf( xmlbuf, sizeof(xmlbuf), "<cacheex>\n<c0>%s</c0>\n<c1>%s</c1>\n<c2>%s</c2>\n<c3>%s</c3>\n<c4>%s</c4>\n<c5>%s</c5>\n<c6>%s</c6>\n<c7>%s</c7>\n<c8>%s</c8>\n<c9>%s</c9>\n<c10>%s</c10>\n<c11>%s</c11>\n<c12>%s</c12>\n<c13>%s</c13>\n<c14>%s</c14>\n<c15>%s</c15>\n<c16>%s</c16>\n</cacheex>\n",cell[0],cell[1],cell[2],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11],cell[12],cell[13],cell[14],cell[15],cell[16] );
					http_send_xml( sock, req, xmlbuf, strlen(xmlbuf));
					return;
				}
				srv = srv->next;
			}
		}
		return;
	}

	/////////////////////////////////////////////
	struct cccam_server_data *cccam = NULL;
	tcp_init(&tcpbuf);
	tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok) );
	if (get_action==ACTION_PAGE) {
		tcp_write(&tcpbuf, sock, http_html, strlen(http_html) );
		tcp_write(&tcpbuf, sock, http_head, strlen(http_head) );
		sprintf( http_buf, html_title, cfg.http.title, "CacheEX"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_write(&tcpbuf, sock, http_link, strlen(http_link) );
		tcp_write(&tcpbuf, sock, http_style, strlen(http_style) );
		// JS
        tcp_write(&tcpbuf, sock, http_javascript, strlen(http_javascript) );
		tcp_writestr(&tcpbuf, sock, "\n<script type='text/javascript'>");
		// ACTIONS REQUEST
		tcp_writestr(&tcpbuf, sock, "\nfunction imgrequest( url, el )\n{\n	var httpRequest;\n	try { httpRequest = new XMLHttpRequest(); }\n	catch (trymicrosoft) { try { httpRequest = new ActiveXObject('Msxml2.XMLHTTP'); } catch (oldermicrosoft) { try { httpRequest = new ActiveXObject('Microsoft.XMLHTTP'); } catch(failed) { httpRequest = false; } } }\n	if (!httpRequest) { alert('Your browser does not support Ajax.'); return false; }\n	if ( typeof(el)!='undefined' ) {\n		el.onclick = null;\n		el.style.opacity = '0.7';\n		httpRequest.onreadystatechange = function()\n		{\n			if (httpRequest.readyState == 4) if (httpRequest.status == 200) el.style.opacity = '0.3';\n		}\n	}\n	httpRequest.open('GET', url, true);\n	httpRequest.send(null);\n}\n");
		// UPD ROW
		tcp_writestr(&tcpbuf, sock, "\nfunction xmlupdateRow( xmlDoc, id )\n{\n	var row = document.getElementById(id);\n	if (!row) return;\n	for (var ci=0; ci<14; ci++) {\n		var el = xmlDoc.getElementsByTagName('c'+ci)[0];\n		if (el && el.childNodes[0]) row.cells.item(ci).innerHTML = el.childNodes[0].nodeValue;\n	}\n	var stel = xmlDoc.getElementsByTagName('c14')[0];\n	if (stel && stel.childNodes[0]) { row.className = row.className.replace(/ row-(online|offline|busy)/,'') + ' row-' + stel.childNodes[0].nodeValue; }\n}\n");
		char url[256];
		sprintf( url, "'/cacheex?action=row&id='+idx");
		sprintf( http_buf, HTTP_UPDATE_ROW, url);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		// UPD DIV
		sprintf( url, "/cacheex?action=div");
		sprintf( http_buf, HTTP_UPDATE_DIV, cfg.http.autorefresh*1000, url);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		//
		tcp_writestr(&tcpbuf, sock, "\nfunction start()\n{\n	setautorefresh(autorefresh);\n}");
		tcp_writestr(&tcpbuf, sock, "\n</script>\n");
		tcp_write(&tcpbuf, sock, http_head_, strlen(http_head_) );
		tcp_writestr(&tcpbuf, sock, "<body onload=\"start();\">");
		tcp_write_menu(&tcpbuf, sock,PAGE_CACHEEX);
		// DIV
		tcp_writestr(&tcpbuf, sock, "\n<div id='mainDiv'>");
	}
	// Info do servico local (v1.51)
	// fix v1.70.10: estava dentro do "if (get_action==ACTION_PAGE)" -- mesmo bug do /newcamd,
	// o updateDiv()/autorefresh (action=div) substitui TODO o innerHTML do #mainDiv e nunca
	// incluia este bloco, por isso desaparecia a cada refresh ou logo apos clicar em
	// on/off/delete. Movido para fora do bloco ACTION_PAGE para ser sempre incluido.
	{
		http_service_open(&tcpbuf, sock, "CacheEX (local services with cacheex)");
#ifdef CCCAM_SRV
		{
			struct cccam_server_data *box = cfg.cccam.server;
			while (box) {
				int n = 0;
				struct cc_client_data *cx = box->cacheexclient;
				while (cx) { if (cx->cacheex_mode) n++; cx = cx->next; }
				char name[64];
				sprintf( name, "CCcam CacheEX %d", box->id);
				http_service_row(&tcpbuf, sock, name, cfg.cccam.version, "--", box->port,
					IS_DISABLED(box->flags)?1:0, box->handle>0, n);
				box = box->next;
			}
		}
#endif
#ifdef CS378X_SRV
		{
			struct camd35_server_data *box = cfg.cs378x.server;
			while (box) {
				int btotal, bconnected, bactive;
				cs378x_clients( box, &btotal, &bconnected, &bactive );
				char name[64];
				sprintf( name, "Cs378x %d", box->id);
				http_service_row(&tcpbuf, sock, name, "MultiCS r1000 v"VERSION_STR, "--", box->port,
					IS_DISABLED(box->flags)?1:0, box->handle>0, btotal);
				box = box->next;
			}
		}
#endif
		{
			struct camd35_server_data *box = cfg.camd35.server;
			while (box) {
				int btotal, bconnected, bactive;
				camd35_clients( box, &btotal, &bconnected, &bactive );
				char name[64];
				sprintf( name, "Camd35 %d", box->id);
				http_service_row(&tcpbuf, sock, name, "MultiCS r1000 v"VERSION_STR, "--", box->port,
					IS_DISABLED(box->flags)?1:0, box->handle>0, btotal);
				box = box->next;
			}
		}
		http_service_close(&tcpbuf, sock);
	}

	sprintf( http_buf,"<tr class=alt3><td colspan=16><b>Total Replies = %d</b> &nbsp;|&nbsp; <b>Total Hits = %d</b></td></tr>",cfg.cacheex.rep, cfg.cacheex.hits); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

	// TABLE
	tcp_writestr(&tcpbuf,sock, "\n<br><table class=maintable width=100%>");
	tcp_writestr(&tcpbuf,sock, "\n<tr><th style='text-align:center'>Client</th><th style='text-align:center'>IP</th><th style='text-align:center'>Mode</th><th style='text-align:center'>Protocol</th><th style='text-align:center'>Node ID</th><th style='text-align:center'>Connected</th><th style='text-align:center'>Push Total</th><th style='text-align:center'>CW Push Local</th><th style='text-align:center'>CW Push Peers</th><th style='text-align:center'>Got</th><th style='text-align:center'>Hits</th><th style='text-align:center'>Ecm Time</th><th style='text-align:center'>Last CW</th><th style='text-align:center'>Last Channel</th><th style='text-align:center'>Caid Provide Sid</th><th style='width:110px;min-width:110px;text-align:center'>Actions</th></tr>");
	int alt=0;

	// CCcam Clients
	cccam = cfg.cccam.server;
	while (cccam) {
		// Count Clients
		int counter = 0;
		struct cc_client_data *cli = cccam->cacheexclient;
		while (cli) {
			if (cli->cacheex_mode) counter++;
			cli = cli->next;
		}
		// test
		if (counter) {
			snprintf( http_buf, sizeof(http_buf),"\n<tr><td class=alt3 colspan=16> CCcam %d (%d)</td></tr>", cccam->id, counter); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			struct cc_client_data *cli = cccam->cacheexclient;
			while (cli) {
				if (cli->cacheex_mode) {
					if (alt==1) alt=2; else alt=1;
					cacheex_cccamclient_cells(cli,cell,0x10000);
					snprintf( http_buf, sizeof(http_buf),"\n<tr class=\"alt%d row-%s\" id=\"Row%d\" onMouseOver='setupdateRow(%d)' onMouseOut='setupdateRow(0)'> <td>%s</td><td align=center>%s</td><td align=center>%s</td><td align=center>%s</td><td align=center>%s</td><td align=center class=\"%s\">%s</td><td align=center>%s</td><td align=center>%s</td><td align=center>%s</td><td align=center>%s</td><td align=center>%s</td><td align=center>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td>%s</td></tr>\n",alt,cell[16],(cli->id+0x10000),(cli->id+0x10000),cell[0],cell[1],cell[2],cell[3],cell[4],cell[16],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11],cell[12],cell[13],cell[14],cell[15]);
					tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				}
				cli = cli->next;
			}
		}
		cccam = cccam->next;
	}

	// CACHEEX Servers
	int counter = 0;
	struct server_data *srv = cfg.cacheexserver;
	while (srv) {
		if (!(srv->flags&FLAG_DELETE))
		if ( (srv->type==TYPE_CCCAM) || (srv->type==TYPE_CS378X) || (srv->type==TYPE_CAMD35) )
		if (srv->cacheex_mode) counter++;
		srv = srv->next;
	}
	// test
	if (counter) {
		snprintf( http_buf, sizeof(http_buf),"\n<tr><td class=alt3 colspan=12> Servers (%d)</td></tr>", counter); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		struct server_data *srv = cfg.cacheexserver;
		while (srv) {
			if (!(srv->flags&FLAG_DELETE))
			if ( (srv->type==TYPE_CCCAM) || (srv->type==TYPE_CS378X) || (srv->type==TYPE_CAMD35) )
			if (srv->cacheex_mode) {
				if (alt==1) alt=2; else alt=1;
				cacheex_server_cells(srv,cell,0x40000);
				snprintf( http_buf, sizeof(http_buf),"<tr class=\"alt%d row-%s\" id=\"Row%d\" onMouseOver='setupdateRow(%d)' onMouseOut='setupdateRow(0)'> <td>%s</td><td align=center>%s</td><td align=center>%s</td><td align=center>%s</td><td align=center>%s</td><td align=center class=\"%s\">%s</td><td align=center>%s</td><td align=center>%s</td><td align=center>%s</td><td align=center>%s</td><td align=center>%s</td><td align=center>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td>%s</td></tr>\n",alt,cell[16],(srv->id+0x40000),(srv->id+0x40000),cell[0],cell[1],cell[2],cell[3],cell[4],cell[16],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11],cell[12],cell[13],cell[14],cell[15]);
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
			srv = srv->next;
		}
	}

	//
	sprintf( http_buf, "</table>");
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

	//
	if (get_action==ACTION_PAGE) {
		tcp_writestr(&tcpbuf, sock, "</div>");
		tcp_writestr(&tcpbuf, sock, "</body></html>");
	}
	tcp_flush(&tcpbuf, sock);
}

#endif

///////////////////////////////////////////////////////////////////////////////

void http_send_cccam_client(int sock, http_request *req)
{
	char http_buf[4*MAX_ECM_SIZE]; // v1.70.26: dump de ECM grande nao cabia em 2048
	struct tcp_buffer_data tcpbuf;


	// Get Params
	char *str_action = isset_get( req, "action");
	char *str_id = isset_get( req, "id"); // Client ID
	char *str_name = isset_get( req, "name"); // Client NAME
	char *str_srvid = isset_get( req, "srvid"); // CCcam Server ID

	// Param 'action'
	int get_action;
	if (str_action) {
		if (!strcmp(str_action,"div")) get_action = ACTION_DIV;
		else if (!strcmp(str_action,"xml")) get_action = ACTION_XML; // Get Clients info in xml
		else if (!strcmp(str_action,"disable")) get_action = ACTION_DISABLE;
		else if (!strcmp(str_action,"enable")) get_action = ACTION_ENABLE;
		else if (!strcmp(str_action,"status")) get_action = ACTION_STATUS;
		else if (!strcmp(str_action,"debug")) get_action = ACTION_DEBUG;
		else if (!strcmp(str_action,"dbginfo")) get_action = ACTION_DBGINFO;
		else if (!strcmp(str_action,"update")) get_action = ACTION_UPDATE;
		else if (!strcmp(str_action,"delete")) get_action = ACTION_DELETE; // v1.51
		else str_action = NULL;
	}
	if (!str_action) { str_action = "page"; get_action = ACTION_PAGE; }

	/////////////////////////////////////////////

	// GET CLIENT
	struct cc_client_data *cli = NULL;
	if (str_id) cli = getcccamclientbyid( atoi(str_id) );
	else if (str_srvid && str_name) {
		struct cccam_server_data *cccam = getcccamserverbyid( atoi(str_srvid) );
		if (cccam) cli = getcccamclientbyname( cccam, str_name );
	}
	if (!cli) { http_send_redirect(sock, "/cccam"); return; }
	//

	if (get_action==ACTION_XML) {
		tcp_init(&tcpbuf);
		tcp_writestr(&tcpbuf, sock, "HTTP/1.1 200 OK\r\nAccept-Ranges: bytes\r\nCache-Control: no-cache, no-store, must-revalidate\r\nConnection: close\r\nContent-Type: application/xml\r\n\r\n");
		tcp_writestr(&tcpbuf, sock, "<client>");
		uint32_t ticks = GetTickCount();
		sprintf(http_buf, "<id>%d</id>", cli->id); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		sprintf(http_buf, "<name>%s</name>", cli->user); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		if (cli->connection.status>0) {
			tcp_writestr(&tcpbuf, sock, "<status>1</status>");
			sprintf( http_buf,"<ip>%s</ip>", (char*)ip2string(cli->ip) ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			char *p = getcountrycodebyip(cli->ip);
			if (p) sprintf(http_buf, "<country>%s</country>", p); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			uint32_t d = (ticks - cli->connection.time)/1000;
			sprintf(http_buf, "<connected>%02dd %02d:%02d:%02d</connected>", d/(3600*24), (d/3600)%24, (d/60)%60, d%60); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			sprintf( http_buf,"<version>%s</version>", cli->version ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			sprintf( http_buf,"<busy>%d</busy>", cli->ecm.busy ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			d = (ticks - cli->lastactivity)/1000;
			sprintf(http_buf, "<lastactivity>%02dd %02d:%02d:%02d</lastactivity>", d/(3600*24), (d/3600)%24, (d/60)%60, d%60); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			if ( cli->lastecm.caid ) {
				sprintf(http_buf, "<lastshare>%04x:%06x:%04x</lastshare>",cli->lastecm.caid,cli->lastecm.prov,cli->lastecm.sid); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				sprintf(http_buf, "<lastsharestatus>%d</lastsharestatus>",cli->lastecm.status); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
		}
		else {
			sprintf(http_buf, "<status>%d</status>",cli->flags&0x0E);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		}
		sprintf(http_buf, "<ecmnb>%d</ecmnb>", cli->ecmnb); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		sprintf(http_buf, "<ecmaccepted>%d</ecmaccepted>", cli->ecmnb-cli->ecmdenied); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		sprintf(http_buf, "<ecmok>%d</ecmok>", cli->ecmok); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_writestr(&tcpbuf, sock, "\n</client>");
		tcp_flush(&tcpbuf, sock);
		return;
	}
	else if (get_action==ACTION_DISABLE) {
		cli->flags |= FLAG_DISABLE;
		if (cli->connection.status>0) cc_disconnect_cli(cli);
		// v1.51: persistente - comenta a F-line no Clients.cfg
		{
			char match[192];
			sprintf( match, "F: %s", cli->user);
			config_line_edit("Clients.cfg", match, 0);
		}
		http_send_ok(sock);
		return;
	}
	else if (get_action==ACTION_ENABLE) {
		cli->flags &= ~FLAG_DISABLE;
		// v1.51: persistente - descomenta a F-line no Clients.cfg
		{
			char match[192];
			sprintf( match, "F: %s", cli->user);
			config_line_edit("Clients.cfg", match, 1);
		}
		http_send_ok(sock);
		return;
	}
	else if (get_action==ACTION_DELETE) {
		// v1.51: DELETE - remove a F-line do Clients.cfg
		cli->flags |= (FLAG_DELETE|FLAG_DISABLE);
		if (cli->connection.status>0) cc_disconnect_cli(cli);
		{
			char match[192];
			sprintf( match, "F: %s", cli->user);
			config_line_edit("Clients.cfg", match, 2);
		}
		http_send_ok(sock);
		return;
	}
	else if (get_action==ACTION_DEBUG) {
		flagdebug = getdbgflag( DBG_CCCAM, cli->parent->id, cli->id);
		http_send_ok(sock);
		return;
	}
	else if (get_action==ACTION_DBGINFO) {
		char dbg[1024];
		sprintf( dbg, "<div class='dbginfo'><b>%s</b> | IP: %s | Status: %s<br>ECM: %d requests, %d denied, %d OK | Last ECM: %us ago | Last DCW: %us ago</div>",
			cli->user, (char*)ip2string(cli->ip),
			cli->connection.status>0?"CONNECTED":(cli->connection.status<0?"CONNECTING...":"OFFLINE"),
			cli->ecmnb, cli->ecmdenied, cli->ecmok,
			(int)(cli->lastecmtime?(GetTickCount()-cli->lastecmtime)/1000:0),
			(int)(cli->lastdcwtime?(GetTickCount()-cli->lastdcwtime)/1000:0));
		http_send_text(sock, dbg);
		return;
	}	else if (get_action==ACTION_STATUS) {
		if (cli->connection.status>0) http_send_text(sock,"connected"); else http_send_text(sock,"disconnected");
		return;
	}
	else if (get_action==ACTION_UPDATE) {
		char *str = isset_get( req, "expire"); // Client ID
		if (str) {
			if ( (str[4]=='-')&&(str[7]=='-') ) strptime(  str, "%Y-%m-%d %H", &cli->enddate);
			else if ( (str[2]=='-')&&(str[5]=='-') ) strptime(  str, "%d-%m-%Y %H", &cli->enddate);
		}
		str = isset_get( req, "active"); // Client ID
		if (str) {
			if (str[0]=='0') {
				cli->flags |= FLAG_DISABLE;
				if (cli->connection.status>0) cc_disconnect_cli(cli);
			}
			else cli->flags &= ~FLAG_DISABLE;
		}
		http_send_text(sock, "OK");
		return;
	}

	tcp_init(&tcpbuf);
	tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok) );
	if (get_action==0) {
		tcp_write(&tcpbuf, sock, http_html, strlen(http_html) );
		tcp_write(&tcpbuf, sock, http_head, strlen(http_head) );
		sprintf( http_buf, html_title, cfg.http.title, "CCcam Client"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_write(&tcpbuf, sock, http_link, strlen(http_link) );
		tcp_write(&tcpbuf, sock, http_style, strlen(http_style) );
		// JS
        tcp_write(&tcpbuf, sock, http_javascript, strlen(http_javascript) );
		tcp_writestr(&tcpbuf, sock, "\n<script type='text/javascript'>");
		// UPD DIV
		char url[256];
		sprintf( url, "/cccamclient?action=div&id=%d", cli->id);
		sprintf( http_buf, HTTP_UPDATE_DIV, cfg.http.autorefresh*1000, url);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		//
		tcp_writestr(&tcpbuf, sock, "\nfunction start()\n{\n	setautorefresh(autorefresh);\n}");
		tcp_writestr(&tcpbuf, sock, "\n</script>\n");
		tcp_write(&tcpbuf, sock, http_head_, strlen(http_head_) );
		tcp_writestr(&tcpbuf, sock, "<body onload=\"start();\">");
		tcp_write_menu(&tcpbuf, sock,0);
		// DIV
		tcp_writestr(&tcpbuf, sock, "<div id='mainDiv'>");
	}

	tcp_writestr(&tcpbuf, sock, "<br><table style=\"padding:0px; margin:0px;\" width=\"100%%\"><tbody>\n" );
	tcp_writestr(&tcpbuf, sock, "<tr><td style=\"vertical-align:top; width:400px;\">\n" );


	tcp_writestr(&tcpbuf, sock, "<table class=infotable><tbody>\n<tr><th colspan=2>Client Informations</th></tr>\n" );
	// NAME
	snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>User name</td><td class=right>%s</td></tr>\n",cli->user);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	// Connection Time
	if (cli->connection.status>0) {
		tcp_writestr(&tcpbuf, sock, "<tr><td class=left>Status</td><td class=right>Connected</td></tr>\n");
		uint32_t d = (GetTickCount()-cli->connection.time)/1000;
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Connection time</td><td class=right>%02dd %02d:%02d:%02d</td></tr>\n", d/(3600*24), (d/3600)%24, (d/60)%60, d%60);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		// IP
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>IP Address</td><td class=right>%s</td></tr>\n",(char*)ip2string(cli->ip) );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		// fd
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>File Descriptor</td><td class=right>%d</td></tr>\n", cli->handle );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		// CCcam Version
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>CCcam Version</td><td class=right>%s</td></tr>",cli->version );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
	else {
		tcp_writestr(&tcpbuf, sock, "<tr><td class=left>Status</td><td class=right>Disconnected</td></tr>\n");
		if (cli->connection.lastseen) {
			uint32_t d = (GetTickCount()-cli->connection.lastseen)/1000;
			snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Last Seen</td><td class=right>%02dd %02d:%02d:%02d</td></tr>\n", d/(3600*24),(d/3600)%24,(d/60)%60,d%60);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		}
	}
	// UPTIME
	if ( cli->connection.uptime || (cli->connection.status>0) ) {
		uint32_t uptime;
		if (cli->connection.status>0) uptime = (GetTickCount()-cli->connection.time)+cli->connection.uptime; else uptime = cli->connection.uptime;
		uptime /= 1000;
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Uptime</td><td class=right>%02dd %02d:%02d:%02d</td></tr>",uptime/(3600*24),(uptime/3600)%24,(uptime/60)%60,uptime%60);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
#ifdef CHECK_NEXTDCW
	snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>DCW CHECK</td><td class=right>%s</td></tr>", yesno(cli->dcwcheck) );
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
#endif
/*
	if (cli->option.nodeid[0]) {
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>NodeID</td><td class=right>%lx</td></tr>", cli->option.nodeid);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
*/
	tcp_writestr(&tcpbuf, sock, "</tbody></table><br>\n" );


	// INFO
	struct client_info_data *info = cli->info;
	if (info) {
		tcp_writestr(&tcpbuf, sock, "<table class=\"infotable\"><tbody>\n" );
		tcp_writestr(&tcpbuf, sock, "<tr><th colspan=2>Additional Informations</th></tr>\n" );
		while (info) {
			snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>%s</td><td class=right>%s</td></tr>\n",info->name,info->value);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			info = info->next;
		}
		tcp_writestr(&tcpbuf, sock, "</tbody></table><br>\n" );
	}

	// Ecm Stat
	tcp_writestr(&tcpbuf, sock, "<table class=\"infotable\"><tbody>\n" );
	tcp_writestr(&tcpbuf, sock, "<tr><th colspan=2>ECM Statistics</th></tr>\n" );
	int ecmaccepted = cli->ecmnb-cli->ecmdenied;
	sprintf( http_buf, "<tr><td class=left>Total ECM requests</td><td class=right>%d</td></tr>\n", cli->ecmnb);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	sprintf( http_buf, "<tr><td class=left>Accepted ECM requests</td><td class=right>%d</td></tr>\n", ecmaccepted);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	sprintf( http_buf, "<tr><td class=left>Good ECM answer</td><td class=right>%d</td></tr>\n", cli->ecmok);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	//Ecm Time
	if (cli->ecmok) {
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Average Time</td><td class=right>%d ms</td></tr>\n",(cli->ecmoktime/cli->ecmok) );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
	// Freeze
	snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Total Freeze</td><td class=right>%d</td></tr>\n", cli->freeze);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

	snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Total Zap</td><td class=right>%d</td></tr>\n", cli->zap);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

	snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Total Logins</td><td class=right>%d</td></tr>\n", cli->nblogin);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

	snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Total Bad Logins</td><td class=right>%d</td></tr>\n", cli->nbloginerror);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

	snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Total differents ip logins</td><td class=right>%d</td></tr>\n", cli->nbdiffip);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

	snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Total DCW client Errors</td><td class=right>%d</td></tr>\n", cli->nbdcwerr);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

	tcp_writestr(&tcpbuf, sock, "</tbody></table><br>\n" );


	tcp_writestr(&tcpbuf, sock, "</td><td style=\"vertical-align:top;\">\n" );

	//Last Used Share
	if ( cli->lastecm.caid ) {
		tcp_writestr(&tcpbuf, sock, "<table class=\"infotable\"><tbody>\n" );
		tcp_writestr(&tcpbuf, sock, "<tr><th>Last Used share</th></tr>\n");
		// Decode Status
		if (cli->lastecm.status)
			snprintf( http_buf, sizeof(http_buf),"<tr><td>Decode success</td></tr>\n");
		else
			snprintf( http_buf, sizeof(http_buf),"<tr><td>Decode failed</td></tr>\n");
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		// Channel
		snprintf( http_buf, sizeof(http_buf),"<tr><td>Channel %s (%dms) %s</td></tr>\n", getchname(cli->lastecm.caid, cli->lastecm.prov, cli->lastecm.sid) , cli->lastecm.decodetime, str_laststatus[cli->lastecm.status] );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

		// Server
		if ( (GetTickCount()-cli->ecm.recvtime) < 20000 ) {
			// From ???
			if (cli->lastecm.status) {
				tcp_writestr(&tcpbuf, sock, "<tr><td>From ");
				src2string(cli->lastecm.dcwsrctype, cli->lastecm.dcwsrcid, http_buf );
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				tcp_writestr(&tcpbuf, sock, "</td></tr>");
			}
			// Last ECM
			ECM_DATA *ecm = cli->lastecm.request;
			// ECM
			snprintf( http_buf, sizeof(http_buf),"<tr><td>ECM(%d): ", ecm->ecmlen); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			array2hex( ecm->ecm, http_buf, ecm->ecmlen );	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			sprintf( http_buf,"</td></tr>\n"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			// DCW
			if (cli->lastecm.status) {
				snprintf( http_buf, sizeof(http_buf),"<tr><td>CW: ");	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				array2hex( ecm->cw, http_buf, 16 );	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				sprintf( http_buf,"</td></tr>\n"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
#ifdef CHECK_NEXTDCW
			if ( ecm->lastdecode.ecm && (ecm->lastdecode.counter>0) ) {
				snprintf( http_buf, sizeof(http_buf),"<tr><td>Previous CW: "); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				array2hex( ecm->lastdecode.dcw, http_buf, 16 ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				tcp_writestr(&tcpbuf, sock, "</td></tr>\n");
				if (ecm->lastdecode.error) {
					snprintf( http_buf, sizeof(http_buf),"<tr><td>Errors = %d</td></tr>\n", ecm->lastdecode.error);
					tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				}
				snprintf( http_buf, sizeof(http_buf),"<tr><td>Total Cycles = %d</td></tr>\n<tr><td>ECM Interval = %ds</td></tr>\n", ecm->lastdecode.counter, ecm->lastdecode.dcwchangetime/1000);
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
#endif

			// Last used share (status do ultimo decode)
			if (cli->lastecm.status==1) {
				tcp_writestr(&tcpbuf, sock, "<tr><td class=success>Decode Success</td></tr>");
			}
			else if (cli->lastecm.status==2) {
				snprintf( http_buf, sizeof(http_buf),"<tr><td class=nok-yellow>channel %s (%dms) NOK (BISS EMU)</td></tr>", getchname(cli->lastecm.caid, cli->lastecm.prov, cli->lastecm.sid), cli->lastecm.decodetime);
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
			//
			if (ecm->server[0].srvid) {
				sprintf( http_buf, "<tr><td><table class='infotable'><tbody><tr><th width='30px'>ID</th><th width='250px'>Server</th><th width='50px'>Status</th><th width='70px'>Start time</th><th width='70px'>End time</th><th width='90px'>Elapsed time</th><th>CW</th></tr></tbody>");
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				int i;
				for(i=0; i<20; i++) {
					if (!ecm->server[i].srvid) break;
					char* str_srvstatus[] = { "WAIT", "OK", "NOK", "BUSY" };
					struct server_data *srv = getsrvbyid(ecm->server[i].srvid);
					if (srv) {
						snprintf( http_buf, sizeof(http_buf),"<tr><td>%d</td><td>%s:%d</td><td>%s</td><td>%dms</td>", i+1, srv->host->name, srv->port, str_srvstatus[ecm->server[i].flag], ecm->server[i].sendtime - ecm->recvtime );
						tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
						// Recv Time
						if (ecm->server[i].statustime>ecm->server[i].sendtime)
							sprintf( http_buf,"<td>%dms</td><td>%dms</td>", ecm->server[i].statustime - ecm->recvtime, ecm->server[i].statustime-ecm->server[i].sendtime );
						else
							sprintf( http_buf,"<td>--</td><td>--</td>");
						tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
						// DCW
						if (ecm->server[i].flag==ECM_SRV_REPLY_GOOD) {
							sprintf( http_buf,"<td>"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
							array2hex( ecm->server[i].dcw, http_buf, 16 );	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
							sprintf( http_buf,"</td>"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
						}
						else {
							sprintf( http_buf,"<td>--</td>");
							tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
						}
						sprintf( http_buf,"</tr>");
						tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					}
				}
				tcp_writestr(&tcpbuf, sock, "</tbody></table></td></tr>\n" );
			}
		}
		tcp_writestr(&tcpbuf, sock, "</tbody></table><br>\n" );
	}

	// Current Busy Ecm
	if (cli->ecm.busy) {
		ECM_DATA *ecm = cli->ecm.request;
		if (ecm) http_send_ecmstatus(&tcpbuf, sock, ecm);
	}

	tcp_writestr(&tcpbuf, sock, "</td></tr></tbody></table>" );

	if (get_action==0) {
		tcp_writestr(&tcpbuf, sock, "</div>");
		tcp_writestr(&tcpbuf, sock, "</body></html>");
	}
	tcp_flush(&tcpbuf, sock);
}


#ifdef MGCAMD_SRV

void getmgcamdcells(struct mg_client_data *cli, char cell[13][2048])
{
	char temp[2048];
	unsigned int ticks = GetTickCount();
	unsigned int d;
	int i;
	for (i=0; i<13; i++) cell[i][0] = 0;
	// [0] CLIENT: user (+realname) + ponto de estado
	{
		const char *dotc = "o";
		if (cli->connection.status>0) {
			int eac = cli->ecmnb-cli->ecmdenied;
			int n = eac ? (cli->ecmok*100)/eac : 0;
			dotc = n>=90 ? "g" : (n>=60 ? "a" : "r");
		}
		else if (cli->flags&FLAG_DISABLE) dotc = "r";
		sprintf( cell[0],"<span class='dot %s'></span><a href='/mgcamdclient?id=%d'>%s</a>",dotc,cli->id,cli->realname?cli->realname:cli->user);
	}
	// [1] PROTOCOLO (real: protocolo + software detectado da box)
	if (cli->connection.status>0) {
		const char *pp = programid(cli->progid);
		snprintf( cell[1], 2048, "Mgcamd (%s)", pp && pp[0] ? pp : "?");
	}
	else
		strcpy( cell[1], " ");
	// [2] IP
	if ( cli->ip ) {
		char *p = getcountrycodebyip(cli->ip);
		if (p) sprintf( cell[2],"<img src='/flag_%s.gif' title='%s'> %s", p, getcountryname(p), (char*)ip2string(cli->ip) );
		else sprintf( cell[2],"%s",(char*)ip2string(cli->ip) );
	}
	else strcpy( cell[2], " ");
	// [3] CONNECTED / [12] estado
	if (cli->connection.status>0) {
		if (cli->ecm.busy) strcpy( cell[12],"busy"); else strcpy( cell[12],"online");
		uint32_t d2 = (GetTickCount()-cli->connection.time)/1000;
		http_age_str(d2, cell[3], 2048);
	}
	else {
		strcpy( cell[12],"offline");
		if (cli->flags&FLAG_DELETE) sprintf( cell[3],"Removed");
		else if (cli->flags&FLAG_EXPIRED) sprintf( cell[3],"Expired");
		else if (cli->flags&FLAG_DISABLE) sprintf( cell[3],"Disabled");
		else sprintf( cell[3],"offline");
	}
#ifdef EXPIREDATE
	if (cli->enddate.tm_year) {
		sprintf( temp,"<br><span class='muted'>Expire: %d-%02d-%02d</span>", 1900+cli->enddate.tm_year, cli->enddate.tm_mon+1, cli->enddate.tm_mday);
		strcat( cell[3], temp );
	}
#endif
	// [4] LOGINS (tooltip com o detalhe)
	sprintf( cell[4], "<span title='Successful: %d | Aborted: %d | Total Zap: %d | Freeze: %d'>%d</span>", cli->nblogin, cli->nbloginerror, cli->zap, cli->freeze, cli->nblogin );
	// [5] ECM TOTAL / [6] ACCEPTED / [7] OK
#ifdef SRV_CSCACHE
	if (cli->cachedcw) sprintf( cell[5], "%d [%d]", cli->ecmnb, cli->cachedcw); else sprintf( cell[5], "%d", cli->ecmnb );
#else
	sprintf( cell[5], "%d", cli->ecmnb );
#endif
	int ecmaccepted = cli->ecmnb-cli->ecmdenied;
	getstatcell( ecmaccepted, cli->ecmnb, cell[6]);
	getstatcell( cli->ecmok, ecmaccepted, cell[7]);
	// [8] ECM TIME
	if (cli->ecmok) sprintf( cell[8],"%d ms",(cli->ecmoktime/cli->ecmok) ); else sprintf( cell[8],"-- ms");
	// [9] CHANNEL NAME / [10] CAID:IDENT
	if ( cli->connection.status<=0 && cli->connection.lastseen) {
		d = (ticks-cli->connection.lastseen)/1000;
		http_age_str(d, temp, sizeof(temp)); sprintf( cell[9], "Last Seen %s", temp);
		strcpy( cell[10], " ");
	}
	else if ( cli->lastecm.caid ) {
		if (cli->lastecm.status) sprintf( cell[9],"<span class=success>%s</span>", getchname(cli->lastecm.caid, cli->lastecm.prov, cli->lastecm.sid));
		else sprintf( cell[9],"<span class=failed>%s</span>", getchname(cli->lastecm.caid, cli->lastecm.prov, cli->lastecm.sid));
		sprintf( cell[10], "<span class='muted'>%04x:%06x:%04x</span>", cli->lastecm.caid, cli->lastecm.prov, cli->lastecm.sid );
	}
	else { strcpy( cell[9], " "); strcpy( cell[10], " "); }
	// [11] ACTIONS
	strcpy( cell[11], "<span style='display:inline-flex;gap:2px;white-space:nowrap;'>");
	if ( !(cli->flags&(FLAG_DELETE|FLAG_EXPIRED)) ) {
		if (cli->flags&FLAG_DISABLE) {
			sprintf( temp," <span class='icobtn on' title='Enable' onclick=\"imgrequest('/mgcamdclient?id=%d&action=enable',this);setTimeout('updateDiv()',600)\">ON</span>",cli->id);
			strcat( cell[11], temp );
		}
		else {
			sprintf( temp," <span class='icobtn off' title='Disable' onclick=\"imgrequest('/mgcamdclient?id=%d&action=disable',this);setTimeout('updateDiv()',600)\">OFF</span>",cli->id);
			strcat( cell[11], temp );
		}
	}
	sprintf( temp," <span class='icobtn del' title='Delete this entry from Clients.cfg' onclick=\"if(confirm('Delete user %s from the config file?')) imgrequest('/mgcamdclient?id=%d&action=delete',this);setTimeout('updateDiv()',900)\">DEL</span>",cli->user,cli->id);
	strcat( cell[11], temp );
	sprintf( temp," <span class='icobtn ed' title='Edit line (popup)' onclick=\"leOpen('mg',%d)\">Edit</span>",cli->id);
	strcat( cell[11], temp );
	strcat( cell[11], "</span>");

}

int total_mgcamd_servers()
{
	int count=0;
	struct mgcamdserver_data *srv = cfg.mgcamd.server;
	while (srv) {
		count++;
		srv = srv->next;
	}
	return count;
}	

void mgcamd_clients( struct mgcamdserver_data *mgcamd, int *total, int *connected, int *active )
{
	*total = 0;
	*connected = 0;
	*active = 0;
	struct mg_client_data *cli = mgcamd->client;
	while (cli) {
		(*total)++;
		if (cli->connection.status>0) {
			(*connected)++;
			if ( (GetTickCount()-cli->lastecmtime) < 20000 ) (*active)++;
		}
		cli=cli->next;
	}
}

void total_mgcamd_clients( int *total, int *connected, int *active )
{
	*total = 0;
	*connected = 0;
	*active = 0;
	struct mgcamdserver_data *mgcamd = cfg.mgcamd.server;
	while (mgcamd) {
		struct mg_client_data *cli = mgcamd->client;
		while (cli) {
			(*total)++;
			if (cli->connection.status>0) {
				(*connected)++;
				if ( (GetTickCount()-cli->lastecmtime) < 20000 ) (*active)++;
			}
			cli=cli->next;
		}
		mgcamd = mgcamd->next;
	}
}


void http_send_mgcamd(int sock, http_request *req)
{
	char http_buf[2048];
	struct tcp_buffer_data tcpbuf;
	char cell[13][2048];

	// Get Params
	char *str_action = isset_get( req, "action");
	char *str_list = isset_get( req, "list");
	char *str_id = isset_get( req, "id"); // server ID
	char *str_clid = isset_get( req, "clid"); // Client ID
	char *str_clname = isset_get( req, "clname"); // Client NAME
	// Param 'action'
	int get_action;
	if (str_action) {
		if (!strcmp(str_action,"div")) get_action = ACTION_DIV;
		else if (!strcmp(str_action,"row")) get_action = ACTION_ROW;
		else if (!strcmp(str_action,"xml")) get_action = ACTION_XML; // Get Clients info in xml
		else if (!strcmp(str_action,"disable")) get_action = ACTION_DISABLE;
		else if (!strcmp(str_action,"enable")) get_action = ACTION_ENABLE;
		else if (!strcmp(str_action,"status")) get_action = ACTION_STATUS;
		else if (!strcmp(str_action,"debug")) get_action = ACTION_DEBUG;
		else str_action = NULL;
	}
	if (!str_action) { str_action = "page"; get_action = ACTION_PAGE; }

	/////////////////////////////////////////////

	if (get_action==ACTION_ROW) {
		// Check for XML ROW
		struct mg_client_data *cli = NULL;
		if (str_clid) {
			cli = getmgcamdclientbyid( atoi(str_clid) );
			if (!cli) return;
		}
		else {
			if (str_id && str_clname) {
				struct mgcamdserver_data *mgcamd = getmgcamdserverbyid( atoi(str_id) );
				if (!mgcamd) return;
				cli = getmgcamdclientbyname( mgcamd, str_clname );
				if (!cli) return;
			}
			else return;
		}
		// Send XML CELLS
		getmgcamdcells(cli,cell);
		int i; for(i=0; i<10; i++) xmlescape( cell[i] );
		char buf[5000] = "";
		snprintf( buf, sizeof(buf), "<mgcamd>\n<c0>%s</c0>\n<c1>%s</c1>\n<c2>%s</c2>\n<c3>%s</c3>\n<c4>%s</c4>\n<c5>%s</c5>\n<c6>%s</c6>\n<c7>%s</c7>\n<c8>%s</c8>\n<c9>%s</c9>\n<c10>%s</c10>\n<c11>%s</c11>\n<c12>%s</c12>\n</mgcamd>\n",cell[0],cell[1],cell[2],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11],cell[12] );
		http_send_xml( sock, req, buf, strlen(buf));
		return;
	}			
	else if (get_action==ACTION_XML) {
		struct mgcamdserver_data *mgcamd = NULL;
		if (str_id) mgcamd = getmgcamdserverbyid( atoi(str_id) );
		tcp_init(&tcpbuf);
		tcp_writestr(&tcpbuf, sock, "HTTP/1.1 200 OK\r\nAccept-Ranges: bytes\r\nCache-Control: no-cache, no-store, must-revalidate\r\nConnection: close\r\nContent-Type: application/xml\r\n\r\n");

		tcp_writestr(&tcpbuf, sock, "<multics>");

		struct mgcamdserver_data *srv;
		if (mgcamd) srv = mgcamd; else srv = cfg.mgcamd.server;
		while (srv) {
			tcp_writestr(&tcpbuf, sock, "\n<mgcamd>");
			sprintf(http_buf, "<id>%d</id>", srv->id); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			sprintf(http_buf, "<port>%d</port>", srv->port); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			sprintf(http_buf, "<status>%d</status>", (srv->handle>0) ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			uint32_t ticks = GetTickCount();
			struct mg_client_data *cli = srv->client;
			while (cli) {
				tcp_writestr(&tcpbuf, sock, "<user>");
				sprintf(http_buf, "<name>%s</name>", cli->user); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				if (cli->connection.status>0) {
					tcp_writestr(&tcpbuf, sock, "<status>1</status>");
					sprintf( http_buf,"<ip>%s</ip>", (char*)ip2string(cli->ip) ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					char *p = getcountrycodebyip(cli->ip);
					if (p) sprintf(http_buf, "<country>%s</country>", p); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					uint32_t d = (ticks - cli->connection.time)/1000;
					sprintf(http_buf, "<connected>%02dd %02d:%02d:%02d</connected>", d/(3600*24), (d/3600)%24, (d/60)%60, d%60); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				}
				else {
					sprintf(http_buf, "<status>%d</status>",cli->flags&0x0E);
					tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				}
				tcp_writestr(&tcpbuf, sock, "</user>");
				cli = cli->next;
			}
			tcp_writestr(&tcpbuf, sock, "\n</mgcamd>");

			if (mgcamd) break; else srv = srv->next;
		}
		tcp_writestr(&tcpbuf, sock, "\n</multics>");
		tcp_flush(&tcpbuf, sock);
		return;
	}


	// Param 'id'
	int get_id = 0;
	if (str_id)	get_id = atoi(str_id);
	// Param 'list'
	int get_list = LIST_ALL;
	if (str_list) {
		if (!strcmp(str_list,"connected")) get_list = LIST_CONNECTED;
		else if (!strcmp(str_list,"all")) get_list = LIST_ALL;
		else str_list = NULL;
	}
	if (!str_list) str_list = "all";
	//
	struct mgcamdserver_data *mgcamd = NULL;
	if (get_id) {
		mgcamd = getmgcamdserverbyid(get_id);
		if (!mgcamd) return;
	}

	tcp_init(&tcpbuf);
	tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok) ); // header tambem no div (XHR exige status line)
	if (get_action==ACTION_PAGE) {

		tcp_write(&tcpbuf, sock, http_html, strlen(http_html) );
		tcp_write(&tcpbuf, sock, http_head, strlen(http_head) );
		sprintf( http_buf, html_title, cfg.http.title, "MGcamd"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_write(&tcpbuf, sock, http_link, strlen(http_link) );
		tcp_write(&tcpbuf, sock, http_style, strlen(http_style) );
		// JS
        tcp_write(&tcpbuf, sock, http_javascript, strlen(http_javascript) );
		tcp_writestr(&tcpbuf, sock, "\n<script type='text/javascript'>");
		// ACTIONS REQUEST
		tcp_writestr(&tcpbuf, sock, "\nfunction imgrequest( url, el )\n{\n	var httpRequest;\n	try { httpRequest = new XMLHttpRequest(); }\n	catch (trymicrosoft) { try { httpRequest = new ActiveXObject('Msxml2.XMLHTTP'); } catch (oldermicrosoft) { try { httpRequest = new ActiveXObject('Microsoft.XMLHTTP'); } catch(failed) { httpRequest = false; } } }\n	if (!httpRequest) { alert('Your browser does not support Ajax.'); return false; }\n	if ( typeof(el)!='undefined' ) {\n		el.onclick = null;\n		el.style.opacity = '0.7';\n		httpRequest.onreadystatechange = function()\n		{\n			if (httpRequest.readyState == 4) if (httpRequest.status == 200) el.style.opacity = '0.3';\n		}\n	}\n	httpRequest.open('GET', url, true);\n	httpRequest.send(null);\n}\n");
		// UPD ROW
		tcp_writestr(&tcpbuf, sock, "\nfunction xmlupdateRow( xmlDoc, id )\n{\n	var row = document.getElementById(id);\n	if (!row) return;\n	for (var ci=0; ci<12; ci++) {\n		var el = xmlDoc.getElementsByTagName('c'+ci)[0];\n		if (el && el.childNodes[0]) row.cells.item(ci).innerHTML = el.childNodes[0].nodeValue;\n	}\n}\n");
		char url[256];
		sprintf( url, "'/mgcamd?action=row&clid='+idx");
		sprintf( http_buf, HTTP_UPDATE_ROW, url);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		// UPD DIV
		sprintf( url, "/mgcamd?action=div&id=%d&list=%s", get_id, str_list);
		sprintf( http_buf, HTTP_UPDATE_DIV, cfg.http.autorefresh*1000, url);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		//
		tcp_writestr(&tcpbuf, sock, "\nfunction start()\n{\n	setautorefresh(autorefresh);\n}");
		tcp_writestr(&tcpbuf, sock, "\n</script>\n");
		tcp_write(&tcpbuf, sock, http_head_, strlen(http_head_) );
		tcp_writestr(&tcpbuf, sock, "<body onload=\"start();\">");
		tcp_write_menu(&tcpbuf, sock,PAGE_MGCAMD);
		// Info do servico local (v1.51)
		{
			http_service_open(&tcpbuf, sock, "Mgcamd Server (servico local)");
			struct mgcamdserver_data *box = cfg.mgcamd.server;
			while ( box ) {
				int btotal, bconnected, bactive;
				mgcamd_clients( box, &btotal, &bconnected, &bactive );
				char keyinfo[64];
				http_key14hex( box->key, keyinfo, sizeof(keyinfo) );
				char name[64];
				sprintf( name, "Mgcamd %d", box->id);
				http_service_row(&tcpbuf, sock, name, "MultiCS r1000 v"VERSION_STR, keyinfo, box->port,
					IS_DISABLED(box->flags)?1:0, box->handle>0, btotal);
				box = box->next;
			}
			http_service_close(&tcpbuf, sock);
		}
		// DIV
		tcp_writestr(&tcpbuf, sock, "<div id='mainDiv'>");
	}

	int total, connected, active;
	tcp_writestr(&tcpbuf, sock, "<select style=\"width:200px;\" onchange=\"parent.location.href='/mgcamd?id='+this.value\">");
	sprintf( http_buf, "<option value=0>ALL (%d)</option>", total_mgcamd_servers());
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	struct mgcamdserver_data *tmp = cfg.mgcamd.server;
	while (tmp) {
		if (get_id==tmp->id) sprintf( http_buf, "<option value=%d selected>[%d] mgcamd %d</option>",tmp->id,tmp->port, tmp->id );
		else sprintf( http_buf, "<option value=%d>[%d] mgcamd %d</option>",tmp->id,tmp->port, tmp->id );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tmp = tmp->next;
	}
	tcp_writestr(&tcpbuf, sock, "</select> ");
	//
	if (mgcamd) mgcamd_clients( mgcamd, &total, &connected, &active ); else total_mgcamd_clients( &total, &connected, &active );
	char *class1 = "button"; char *class2 = "sbutton";
	char *class;
	if (get_list==LIST_ACTIVE) class = class2; else class = class1;
	sprintf( http_buf, "<input type=button class=%s onclick=\"parent.location='/mgcamd?id=%d&amp;list=active'\" value='Active Clients (%d)'>", class, get_id, active);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	if (get_list==LIST_CONNECTED) class = class2; else class = class1;
	sprintf( http_buf, " <input type=button class=%s onclick=\"parent.location='/mgcamd?id=%d&amp;list=connected'\" value='Connected Clients (%d)'>", class, get_id, connected);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	if (get_list==LIST_ALL) class = class2; else class = class1;
	sprintf( http_buf, " <input type=button class=%s onclick=\"parent.location='/mgcamd?id=%d&amp;list=all'\" value='All Clients (%d)'>", class, get_id, total);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	//
	if (get_id) { // One Server Selected
		// Table
		sprintf( http_buf, "\n<table class=maintable width=100%%><tr><th>Client</th><th>Protocolo</th><th>IP</th><th>Connected</th><th>Logins</th><th>ECM Total</th><th>ECM Accepted</th><th>ECM OK</th><th>ECM Time</th><th>Channel Name</th><th>CAID : IDENT : SID</th><th style='width:110px;min-width:110px;'>Actions</th></tr>");
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		struct mg_client_data *cli = mgcamd->client;
		int alt=0;
		if (get_list==LIST_ACTIVE) {
			while (cli) {
				if ( (cli->connection.status>0)&&((GetTickCount()-cli->lastecmtime) < 20000) ) {
					if (alt==1) alt=2; else alt=1;
					getmgcamdcells(cli,cell);
					snprintf( http_buf, sizeof(http_buf),"\n<tr id=\"Row%d\" class=\"alt%d row-%s\" onMouseOver='setupdateRow(%d)' onMouseOut='setupdateRow(0)'> <td>%s</td><td>%s</td><td>%s</td><td class=\"%s\">%s</td><td align=center>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td>%s</td></tr>\n",cli->id,alt,cell[12],cli->id,cell[0],cell[1],cell[2],cell[12],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11]);
					tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				}
				cli = cli->next;
			}
		}
		else if (get_list==LIST_CONNECTED) {
			while (cli) {
				if (cli->connection.status>0) {
					if (alt==1) alt=2; else alt=1;
					getmgcamdcells(cli,cell);
					snprintf( http_buf, sizeof(http_buf),"\n<tr id=\"Row%d\" class=\"alt%d row-%s\" onMouseOver='setupdateRow(%d)' onMouseOut='setupdateRow(0)'> <td>%s</td><td>%s</td><td>%s</td><td class=\"%s\">%s</td><td align=center>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td>%s</td></tr>\n",cli->id,alt,cell[12],cli->id,cell[0],cell[1],cell[2],cell[12],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11]);
					tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				}
				cli = cli->next;
			}
		}
		else { // ALL
			while (cli) {
				if (alt==1) alt=2; else alt=1;
				getmgcamdcells(cli,cell);
				snprintf( http_buf, sizeof(http_buf),"\n<tr id=\"Row%d\" class=\"alt%d row-%s\" onMouseOver='setupdateRow(%d)' onMouseOut='setupdateRow(0)'> <td>%s</td><td>%s</td><td>%s</td><td class=\"%s\">%s</td><td align=center>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td>%s</td></tr>\n",cli->id,alt,cell[12],cli->id,cell[0],cell[1],cell[2],cell[12],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11]);
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				cli = cli->next;
			}
		}
		sprintf( http_buf, "\n</table>");
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}

	else {
		// Table
		tcp_writestr(&tcpbuf,sock, "\n<table class=maintable width=100%>");
		tcp_writestr(&tcpbuf,sock, "\n<tr><th>Client</th><th>Protocolo</th><th>IP</th><th>Connected</th><th>Logins</th><th>ECM Total</th><th>ECM Accepted</th><th>ECM OK</th><th>ECM Time</th><th>Channel Name</th><th>CAID : IDENT : SID</th><th style='width:110px;min-width:110px;'>Actions</th></tr>");
		int alt=0;
		mgcamd = cfg.mgcamd.server;
		while (mgcamd) {
			int total, connected, active;
			mgcamd_clients( mgcamd, &total, &connected, &active );
			if ( (get_list==LIST_ACTIVE) && active ) {
				snprintf( http_buf, sizeof(http_buf),"\n<tr><td class=alt3 colspan=12> mgcamd %d (%d)</td></tr>", mgcamd->id, active); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				struct mg_client_data *cli = mgcamd->client;
				while (cli) {
					if ( (cli->connection.status>0)&&((GetTickCount()-cli->lastecmtime) < 20000) ) {
						if (alt==1) alt=2; else alt=1;
						getmgcamdcells(cli,cell);
						snprintf( http_buf, sizeof(http_buf),"\n<tr id=\"Row%d\" class=\"alt%d row-%s\" onMouseOver='setupdateRow(%d)' onMouseOut='setupdateRow(0)'> <td>%s</td><td>%s</td><td>%s</td><td class=\"%s\">%s</td><td align=center>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td>%s</td></tr>\n",cli->id,alt,cell[12],cli->id,cell[0],cell[1],cell[2],cell[12],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11]);
						tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					}
					cli = cli->next;
				}
			}
			else if ( (get_list==LIST_ALL) && total ) {
				snprintf( http_buf, sizeof(http_buf),"\n<tr><td class=alt3 colspan=12> mgcamd %d (%d)</td></tr>", mgcamd->id, total); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				struct mg_client_data *cli = mgcamd->client;
				while (cli) {
					if (alt==1) alt=2; else alt=1;
					getmgcamdcells(cli,cell);
					snprintf( http_buf, sizeof(http_buf),"\n<tr id=\"Row%d\" class=\"alt%d row-%s\" onMouseOver='setupdateRow(%d)' onMouseOut='setupdateRow(0)'> <td>%s</td><td>%s</td><td>%s</td><td class=\"%s\">%s</td><td align=center>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td>%s</td></tr>\n",cli->id,alt,cell[12],cli->id,cell[0],cell[1],cell[2],cell[12],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11]);
					tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					cli = cli->next;
				}
			}
			else if ( (get_list==LIST_CONNECTED) && connected ) {
				snprintf( http_buf, sizeof(http_buf),"\n<tr><td class=alt3 colspan=12> mgcamd %d (%d)</td></tr>", mgcamd->id, connected); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				struct mg_client_data *cli = mgcamd->client;
				while (cli) {
					if (cli->connection.status>0) {
						if (alt==1) alt=2; else alt=1;
						getmgcamdcells(cli,cell);
						snprintf( http_buf, sizeof(http_buf),"\n<tr id=\"Row%d\" class=\"alt%d row-%s\" onMouseOver='setupdateRow(%d)' onMouseOut='setupdateRow(0)'> <td>%s</td><td>%s</td><td>%s</td><td class=\"%s\">%s</td><td align=center>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td align=center>%s</td><td>%s</td><td>%s</td><td>%s</td></tr>\n",cli->id,alt,cell[12],cli->id,cell[0],cell[1],cell[2],cell[12],cell[3],cell[4],cell[5],cell[6],cell[7],cell[8],cell[9],cell[10],cell[11]);
						tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					}
					cli = cli->next;
				}
			}
			mgcamd = mgcamd->next;
		}
		sprintf( http_buf, "</table>");
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
	if (get_action==ACTION_PAGE) {
		tcp_writestr(&tcpbuf, sock, "</div>");
		tcp_writestr(&tcpbuf, sock, "</body></html>");
	}

	tcp_flush(&tcpbuf, sock);
}


///////////////////////////////////////////////////////////////////////////////

void http_send_mgcamd_client(int sock, http_request *req)
{
	char http_buf[4*MAX_ECM_SIZE]; // v1.70.26: dump de ECM grande nao cabia em 2048
	struct tcp_buffer_data tcpbuf;

	// Get Params
	char *str_action = isset_get( req, "action");
	char *str_id = isset_get( req, "id"); // Client ID
	char *str_name = isset_get( req, "name"); // Client NAME
	char *str_srvid = isset_get( req, "srvid"); // CCcam Server ID

	// Action
	int get_action = ACTION_PAGE;
	if (str_action) {
		if (!strcmp(str_action,"div")) get_action = ACTION_DIV;
		else if (!strcmp(str_action,"row")) get_action = ACTION_ROW;
		else if (!strcmp(str_action,"disable")) get_action = ACTION_DISABLE;
		else if (!strcmp(str_action,"enable")) get_action = ACTION_ENABLE;
		else if (!strcmp(str_action,"status")) get_action = ACTION_STATUS;
		else if (!strcmp(str_action,"debug")) get_action = ACTION_DEBUG;
		else if (!strcmp(str_action,"dbginfo")) get_action = ACTION_DBGINFO;
		else if (!strcmp(str_action,"update")) get_action = ACTION_UPDATE;
		else if (!strcmp(str_action,"delete")) get_action = ACTION_DELETE; // v1.51
		else str_action = NULL;
	}
	if (!str_action) { str_action = "page"; get_action = ACTION_PAGE; }

	/////////////////////////////////////////////

	// GET CLIENT
	struct mg_client_data *cli = NULL;
	if (str_id) cli = getmgcamdclientbyid( atoi(str_id) );
	else if (str_srvid && str_name) {
		struct mgcamdserver_data *mgcamd = getmgcamdserverbyid( atoi(str_srvid) );
		if (mgcamd) cli = getmgcamdclientbyname( mgcamd, str_name );
	}
	if (!cli) return;
	//
	if (get_action==ACTION_DISABLE) {
		cli->flags |= FLAG_DISABLE;
		if (cli->connection.status>0) mg_disconnect_cli(cli);
		// v1.51: persistente - comenta a M-line no Clients.cfg
		{
			char match[192];
			sprintf( match, "MG: %s", cli->user); // fix: o parser (config.c) aceita MG:/MGUSER:/MGCAMD USER:, nunca "M:" -- sem isto, enable/disable/delete nunca persistia no Clients.cfg
			config_line_edit("Clients.cfg", match, 0);
		}
		http_send_ok(sock);
		return;
	}
	else if (get_action==ACTION_ENABLE) {
		cli->flags &= ~FLAG_DISABLE;
		// v1.51: persistente - descomenta a M-line no Clients.cfg
		{
			char match[192];
			sprintf( match, "MG: %s", cli->user); // fix: o parser (config.c) aceita MG:/MGUSER:/MGCAMD USER:, nunca "M:" -- sem isto, enable/disable/delete nunca persistia no Clients.cfg
			config_line_edit("Clients.cfg", match, 1);
		}
		http_send_ok(sock);
		return;
	}
	else if (get_action==ACTION_DELETE) {
		// v1.51: DELETE - remove a M-line do Clients.cfg
		cli->flags |= (FLAG_DELETE|FLAG_DISABLE);
		if (cli->connection.status>0) mg_disconnect_cli(cli);
		{
			char match[192];
			sprintf( match, "MG: %s", cli->user); // fix: o parser (config.c) aceita MG:/MGUSER:/MGCAMD USER:, nunca "M:" -- sem isto, enable/disable/delete nunca persistia no Clients.cfg
			config_line_edit("Clients.cfg", match, 2);
		}
		http_send_ok(sock);
		return;
	}
	else if (get_action==ACTION_STATUS) {
		if (cli->connection.status>0) http_send_text(sock,"connected"); else http_send_text(sock,"disconnected");
		return;
	}
	else if (get_action==ACTION_DEBUG) {
		flagdebug = getdbgflag( DBG_MGCAMD, 0, cli->id);
		http_send_ok(sock);
		return;
	}
	else if (get_action==ACTION_DBGINFO) {
		char dbg[1024];
		sprintf( dbg, "<div class='dbginfo'><b>%s</b> | IP: %s | Status: %s<br>ECM: %d requests, %d denied, %d OK | Last ECM: %us ago | Last DCW: %us ago</div>",
			cli->user, (char*)ip2string(cli->ip),
			cli->connection.status>0?"CONNECTED":(cli->connection.status<0?"CONNECTING...":"OFFLINE"),
			cli->ecmnb, cli->ecmdenied, cli->ecmok,
			(int)(cli->lastecmtime?(GetTickCount()-cli->lastecmtime)/1000:0),
			(int)(cli->lastdcwtime?(GetTickCount()-cli->lastdcwtime)/1000:0));
		http_send_text(sock, dbg);
		return;
	}
	else if (get_action==ACTION_UPDATE) {
		char *str = isset_get( req, "expire"); // Client ID
		if (str) {
			if ( (str[4]=='-')&&(str[7]=='-') ) strptime(  str, "%Y-%m-%d %H", &cli->enddate);
			else if ( (str[2]=='-')&&(str[5]=='-') ) strptime(  str, "%d-%m-%Y %H", &cli->enddate);
		}
		str = isset_get( req, "active"); // Client ID
		if (str) {
			if (str[0]=='0') {
				cli->flags |= FLAG_DISABLE;
				if (cli->connection.status>0) mg_disconnect_cli(cli);
			}
			else cli->flags &= ~FLAG_DISABLE;
		}
		http_send_text(sock, "OK");
		return;
	}

	//
	tcp_init(&tcpbuf);
	tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok) ); // header tambem no div (XHR exige status line)
	if (get_action==ACTION_PAGE) {

		tcp_write(&tcpbuf, sock, http_html, strlen(http_html) );
		tcp_write(&tcpbuf, sock, http_head, strlen(http_head) );
		sprintf( http_buf, html_title, cfg.http.title, "Mgcamd Client"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		tcp_write(&tcpbuf, sock, http_link, strlen(http_link) );
		tcp_write(&tcpbuf, sock, http_style, strlen(http_style) );
		// JS
        tcp_write(&tcpbuf, sock, http_javascript, strlen(http_javascript) );
		tcp_writestr(&tcpbuf, sock, "\n<script type='text/javascript'>");
		// UPD DIV
		char url[256];
		sprintf( url, "/mgcamdclient?id=%d&action=div", cli->id);
		sprintf( http_buf, HTTP_UPDATE_DIV, cfg.http.autorefresh*1000, url);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		//
		tcp_writestr(&tcpbuf, sock, "\nfunction start()\n{\n	setautorefresh(autorefresh);\n}");
		tcp_writestr(&tcpbuf, sock, "\n</script>\n");
		tcp_write(&tcpbuf, sock, http_head_, strlen(http_head_) );
		tcp_writestr(&tcpbuf, sock, "<body onload=\"start();\">");
		tcp_write_menu(&tcpbuf, sock,0);
		// DIV
		tcp_writestr(&tcpbuf, sock, "<div id='mainDiv'>");
	}

	tcp_writestr(&tcpbuf, sock, "<table style=\"padding:0px; margin:0px;\" width=\"100%%\"><tbody>\n" );
	tcp_writestr(&tcpbuf, sock, "<tr><td style=\"vertical-align:top; width:400px;\">\n" );

	tcp_writestr(&tcpbuf, sock, "<table class=infotable><tbody>\n<tr><th colspan=2>Client Informations</th></tr>\n" );
	// NAME
	snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>User name</td><td class=right>%s</td></tr>\n",cli->user);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	// Connection Time
	if (cli->connection.status>0) {
		tcp_writestr(&tcpbuf, sock, "<tr><td class=left>Status</td><td class=right>Connected</td></tr>\n");
		uint32_t d = (GetTickCount()-cli->connection.time)/1000;
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Connection time</td><td class=right>%02dd %02d:%02d:%02d</td></tr>\n", d/(3600*24), (d/3600)%24, (d/60)%60, d%60);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		// IP
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>IP Address</td><td class=right>%s</td></tr>\n",(char*)ip2string(cli->ip) );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		// Program ID
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Client Program</td><td class=right>%s(%04x)</td></tr>",programid(cli->progid), cli->progid );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
	else {
		tcp_writestr(&tcpbuf, sock, "<tr><td class=left>Status</td><td class=right>Disconnected</td></tr>\n");
		if ( cli->connection.lastseen ) {
			uint32_t d = (GetTickCount()-cli->connection.lastseen)/1000;
			snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Last Seen</td><td class=right>%02dd %02d:%02d:%02d</td></tr>\n", d/(3600*24),(d/3600)%24,(d/60)%60,d%60);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		}
	}
	// UPTIME
	if ( cli->connection.uptime || (cli->connection.status>0) ) {
		uint32_t uptime;
		if (cli->connection.status>0) uptime = (GetTickCount()-cli->connection.time)+cli->connection.uptime; else uptime = cli->connection.uptime;
		uptime /= 1000;
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Uptime</td><td class=right>%02dd %02d:%02d:%02d</td></tr>",uptime/(3600*24),(uptime/3600)%24,(uptime/60)%60,uptime%60);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
#ifdef CHECK_NEXTDCW
	snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>DCW CHECK</td><td class=right>%s</td></tr>", yesno(cli->dcwcheck) );
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
#endif
	tcp_writestr(&tcpbuf, sock, "</tbody></table><br>\n" );


	// INFO
	struct client_info_data *info = cli->info;
	if (info) {
		tcp_writestr(&tcpbuf, sock, "<table class=\"infotable\"><tbody>\n" );
		tcp_writestr(&tcpbuf, sock, "<tr><th colspan=2>Additional Informations</th></tr>\n" );
		while (info) {
			snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>%s</td><td class=right>%s</td></tr>\n",info->name,info->value);
			tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			info = info->next;
		}
		tcp_writestr(&tcpbuf, sock, "</tbody></table><br>\n" );
	}

	// Ecm Stat
	tcp_writestr(&tcpbuf, sock, "<table class=\"infotable\"><tbody>\n" );
	tcp_writestr(&tcpbuf, sock, "<tr><th colspan=2>ECM Statistics</th></tr>\n" );
	int ecmaccepted = cli->ecmnb-cli->ecmdenied;
	sprintf( http_buf, "<tr><td class=left>Total ECM requests</td><td class=right>%d</td></tr>\n", cli->ecmnb);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	sprintf( http_buf, "<tr><td class=left>Accepted ECM requests</td><td class=right>%d</td></tr>\n", ecmaccepted);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	sprintf( http_buf, "<tr><td class=left>Good ECM answer</td><td class=right>%d</td></tr>\n", cli->ecmok);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	//Ecm Time
	if (cli->ecmok) {
		snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Average Time</td><td class=right>%d ms</td></tr>\n",(cli->ecmoktime/cli->ecmok) );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
#ifdef SRV_CSCACHE
	sprintf( http_buf, "<tr><td class=left>Cached CW</td><td class=right>%d</td></tr>\n", cli->cachedcw);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
#endif
	// Freeze
	snprintf( http_buf, sizeof(http_buf),"<tr><td class=left>Total Freeze</td><td class=right>%d</td></tr>\n", cli->freeze);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	tcp_writestr(&tcpbuf, sock, "</tbody></table><br>\n" );


	tcp_writestr(&tcpbuf, sock, "</td><td style=\"vertical-align:top;\">\n" );

	//Last Used Share
	if ( cli->lastecm.caid ) {
		tcp_writestr(&tcpbuf, sock, "<table class=\"infotable\"><tbody>\n" );
		tcp_writestr(&tcpbuf, sock, "<tr><th>Last Used share</th></tr>\n");
		// Decode Status
		if (cli->lastecm.status)
			snprintf( http_buf, sizeof(http_buf),"<tr><td>Decode success</td></tr>\n");
		else
			snprintf( http_buf, sizeof(http_buf),"<tr><td>Decode failed</td></tr>\n");
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
		// Channel
		snprintf( http_buf, sizeof(http_buf),"<tr><td>Channel %s (%dms) %s</td></tr>\n", getchname(cli->lastecm.caid, cli->lastecm.prov, cli->lastecm.sid) , cli->lastecm.decodetime, str_laststatus[cli->lastecm.status] );
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

		// Server
		if ( (GetTickCount()-cli->ecm.recvtime) < 20000 ) {
			// From ???
			if (cli->lastecm.status) {
				tcp_writestr(&tcpbuf, sock, "<tr><td>From ");
				src2string(cli->lastecm.dcwsrctype, cli->lastecm.dcwsrcid, http_buf );
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				tcp_writestr(&tcpbuf, sock, "</td></tr>");
			}
			// Last ECM
			ECM_DATA *ecm = cli->lastecm.request;
			// ECM
			snprintf( http_buf, sizeof(http_buf),"<tr><td>ECM(%d): ", ecm->ecmlen); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			array2hex( ecm->ecm, http_buf, ecm->ecmlen );	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			sprintf( http_buf,"</td></tr>\n"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			// DCW
			if (cli->lastecm.status) {
				snprintf( http_buf, sizeof(http_buf),"<tr><td>CW: ");	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				array2hex( ecm->cw, http_buf, 16 );	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				sprintf( http_buf,"</td></tr>\n"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
#ifdef CHECK_NEXTDCW
			if ( ecm->lastdecode.ecm && (ecm->lastdecode.counter>0) ) {
				snprintf( http_buf, sizeof(http_buf),"<tr><td>Previous CW: "); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				array2hex( ecm->lastdecode.dcw, http_buf, 16 ); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				tcp_writestr(&tcpbuf, sock, "</td></tr>\n");
				if (ecm->lastdecode.error) {
					snprintf( http_buf, sizeof(http_buf),"<tr><td>Errors = %d</td></tr>\n", ecm->lastdecode.error);
					tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				}
				snprintf( http_buf, sizeof(http_buf),"<tr><td>Total Cycles = %d</td></tr>\n<tr><td>ECM Interval = %ds</td></tr>\n", ecm->lastdecode.counter, ecm->lastdecode.dcwchangetime/1000);
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
#endif
			// Last used share (status do ultimo decode)
			if (cli->lastecm.status==1) {
				tcp_writestr(&tcpbuf, sock, "<tr><td class=success>Decode Success</td></tr>");
			}
			else if (cli->lastecm.status==2) {
				snprintf( http_buf, sizeof(http_buf),"<tr><td class=nok-yellow>channel %s (%dms) NOK (BISS EMU)</td></tr>", getchname(cli->lastecm.caid, cli->lastecm.prov, cli->lastecm.sid), cli->lastecm.decodetime);
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
			//
			if (ecm->server[0].srvid) {
				sprintf( http_buf, "<tr><td><table class='infotable'><tbody><tr><th width='30px'>ID</th><th width='250px'>Server</th><th width='50px'>Status</th><th width='70px'>Start time</th><th width='70px'>End time</th><th width='90px'>Elapsed time</th><th>CW</th></tr></tbody>");
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
				int i;
				for(i=0; i<20; i++) {
					if (!ecm->server[i].srvid) break;
					char* str_srvstatus[] = { "WAIT", "OK", "NOK", "BUSY" };
					struct server_data *srv = getsrvbyid(ecm->server[i].srvid);
					if (srv) {
						snprintf( http_buf, sizeof(http_buf),"<tr><td>%d</td><td>%s:%d</td><td>%s</td><td>%dms</td>", i+1, srv->host->name, srv->port, str_srvstatus[ecm->server[i].flag], ecm->server[i].sendtime - ecm->recvtime );
						tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
						// Recv Time
						if (ecm->server[i].statustime>ecm->server[i].sendtime)
							sprintf( http_buf,"<td>%dms</td><td>%dms</td>", ecm->server[i].statustime - ecm->recvtime, ecm->server[i].statustime-ecm->server[i].sendtime );
						else
							sprintf( http_buf,"<td>--</td><td>--</td>");
						tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
						// DCW
						if (ecm->server[i].flag==ECM_SRV_REPLY_GOOD) {
							sprintf( http_buf,"<td>"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
							array2hex( ecm->server[i].dcw, http_buf, 16 );	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
							sprintf( http_buf,"</td>"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
						}
						else {
							sprintf( http_buf,"<td>--</td>");
							tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
						}
						sprintf( http_buf,"</tr>");
						tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					}
				}
				tcp_writestr(&tcpbuf, sock, "</tbody></table></td></tr>\n" );
			}
		}
		tcp_writestr(&tcpbuf, sock, "</tbody></table><br>\n" );
	}

	// Current Busy Ecm
	if (cli->ecm.busy) {
		ECM_DATA *ecm = cli->ecm.request;
		if (ecm) http_send_ecmstatus(&tcpbuf, sock, ecm);
	}

	tcp_writestr(&tcpbuf, sock, "</td></tr></tbody></table>" );

	if (get_action==ACTION_PAGE) {
		tcp_writestr(&tcpbuf, sock, "</div>");
		tcp_writestr(&tcpbuf, sock, "</body></html>");
	}
	tcp_flush(&tcpbuf, sock);
}


#endif




#ifdef TESTCHANNEL

// ---------------- PACKAGES (dashboard por satelite/pacote) ----------------
struct pkg_data {
	const char *sat;
	const char *name;
	uint16_t caid;
	uint32_t ident;
	const char *note;
};
static const struct pkg_data pkg_table[] = {
	{ "Hispasat 30W", "Abertis TDT (BISS)", 0x2600, 0x000000, "" },
	{ "Hispasat 30W", "MEO", 0x1814, 0x005211, "ident real" },
	{ "Hispasat 30W", "MEO", 0x1814, 0x000007, "ID_SAT" },
	{ "Hispasat 30W", "NOS", 0x1802, 0x000000, "wildcard (o unico em uso)" },
	{ "Hispasat 30W", "NOS", 0x1802, 0x004901, "ID Cabo - Old" },
	{ "Hispasat 30W", "NOS", 0x1802, 0x004801, "ID Cabo - Nagra" },
	{ "Hotbird 13E", "Canal+ Polska", 0x1813, 0x000068, "tunel Seca/Nagra" },
	{ "Hotbird 13E", "Canal+ Polska", 0x1884, 0x000000, "Cayman" },
	{ "Hotbird 13E", "Polsat Box", 0x1803, 0x000000, "" },
	{ "Hotbird 13E", "Polsat Box", 0x186C, 0x000000, "Merlin" },
	{ "Hotbird 13E", "Tivusat", 0x1856, 0x000000, "4K" },
	{ "Hotbird 13E", "Tivusat", 0x183E, 0x000000, "HD" },
	{ "Hotbird 13E", "Tivusat", 0x183D, 0x000000, "SD" },
	{ "Hotbird 13E", "SRG SSR", 0x0500, 0x060200, "" },
	{ "Hotbird 13E", "Bis TV", 0x0500, 0x042830, "" },
	{ "Hotbird 13E", "Adultos", 0x0500, 0x051E00, "" },
	{ "Astra 19.2E", "Movistar+", 0x1810, 0x000000, "" },
	{ "Astra 19.2E", "Movistar+", 0x1810, 0x004001, "Seca tunel" },
	{ "Astra 19.2E", "Canal+ France", 0x1811, 0x003311, "Nagra Merlin" },
	{ "Astra 19.2E", "Canal+ France", 0x0500, 0x032830, "Viaccess" },
	{ "Astra 19.2E", "TNT SAT", 0x1818, 0x000000, "TNTSAT 7" },
	{ "Astra 19.2E", "TNT SAT", 0x0500, 0x030B00, "Viaccess" },
	{ "Astra 19.2E", "Sky DE", 0x098D, 0x000000, "V15" },
	{ "Astra 19.2E", "Sky DE", 0x098C, 0x000000, "V14" },
	{ "Astra 19.2E", "HD+", 0x1830, 0x000000, "HD01" },
	{ "Astra 19.2E", "HD+", 0x1843, 0x000000, "HD02" },
	{ "Astra 19.2E", "HD+", 0x1860, 0x000000, "HD03" },
	{ "Astra 19.2E", "HD+", 0x186A, 0x003411, "HD04" },
	{ "Astra 19.2E", "HD+", 0x188A, 0x000000, "HD05" },
	{ "Astra 19.2E", "Canal Digitaal", 0x1817, 0x000000, "Nagra Merlin" },
	{ "Astra 19.2E", "Canal Digitaal", 0x0100, 0x00006A, "Seca3" },
	{ "Astra 19.2E", "Canal Digitaal", 0x0500, 0x051900, "Viaccess" },
	{ "Astra 19.2E", "TV Vlaanderen", 0x181D, 0x000000, "" },
	{ "Astra 19.2E", "Austriasat", 0x0624, 0x000000, "Irdeto2" },
	{ "Astra 19.2E", "Austriasat", 0x098C, 0x000002, "NDS" },
};

// perfil que aceita este caid:ident (procura exata como getcsbycaidprov)
static struct cardserver_data *pkg_findcs(uint16_t caid, uint32_t ident)
{
	struct cardserver_data *cs = cfg.cardserver;
	while (cs) {
		if (cs->card.caid==caid) {
			int i;
			for (i=0; i<cs->card.nbprov; i++)
				if (cs->card.prov[i].id==ident) return cs;
			if ( (caid>=0x1800 && caid<=0x19FF) || (caid>=0x0900 && caid<=0x09FF) || (caid>=0x0B00 && caid<=0x0BFF) ) {
				if (ident==0) return cs;
			}
			if ( (caid!=0x0100) && (caid!=0x0500) && ident==0 ) return cs;
		}
		cs = cs->next;
	}
	return NULL;
}

// readers com card compativel com este caid:ident
static int pkg_count_readers(uint16_t caid, uint32_t ident, char *out, int outsz)
{
	int n = 0;
	out[0] = 0;
	struct server_data *srv = cfg.server;
	while (srv) {
		if ( IS_DISABLED(srv->flags) ) { srv = srv->next; continue; }
		struct cs_card_data *card = srv->card;
		while (card) {
			if (card->caid==caid) {
				int match = 0;
				if (ident==0) {
					if ( (caid!=0x0100) && (caid!=0x0500) ) match = 1;
					else {
						int i;
						for (i=0; i<card->nbprov; i++) if (card->prov[i]==ident) { match = 1; break; }
					}
				}
				else {
					int i;
					for (i=0; i<card->nbprov; i++) if (card->prov[i]==ident) { match = 1; break; }
					if (!match && card->nbprov==1 && card->prov[0]==0) match = 1; // card "todos"
				}
				if (match) {
					n++;
					if ( (int)strlen(out)+strlen(srv->host->name)+12 < outsz )
						sprintf(out+strlen(out), "%s%s:%d", n>1?", ":"", srv->host->name, srv->port);
					break;
				}
			}
			card = card->next;
		}
		srv = srv->next;
	}
	return n;
}

void http_send_packages_table(struct tcp_buffer_data *tcpbuf, int sock)
{
	char http_buf[4096];
	tcp_writestr(tcpbuf, sock, "<div class='stat-section' style='margin:10px 0'><h3 class='stitle'>Packages Info</h3>");
	int np = (int)(sizeof(pkg_table)/sizeof(pkg_table[0]));
	const char *lastsat = "";
	int i, alt = 0;
	for (i=0; i<np; i++) {
		if (strcmp(pkg_table[i].sat, lastsat)) {
			if (lastsat[0]) tcp_writestr(tcpbuf, sock, "</table><br>");
			lastsat = pkg_table[i].sat;
			sprintf( http_buf, "<h4 class='ssub'>%s</h4>", lastsat);
			tcp_writestr(tcpbuf, sock, http_buf);
			tcp_writestr(tcpbuf, sock, "<table class=maintable width=100%><tr>"
				"<th width=120px>Package</th><th width=56px>Caid</th><th width=76px>Ident</th><th>Description</th>"
				"<th width=110px>Profile</th><th width=100px>Total ECM OK</th><th width=170px>Options/Filters</th><th width=150px>Total Readers/Servers</th></tr>");
		}
		if (alt==1) alt=2; else alt=1;

		struct cardserver_data *cs = pkg_findcs(pkg_table[i].caid, pkg_table[i].ident);
		char profcell[160];
		char okcell[120];
		char filtcell[520];
		if (cs) {
			sprintf( profcell, "<a href='/profile?id=%d'>%s</a> (%d)", cs->id, cs->name, cs->newcamd.port);
			if (cs->ecmaccepted) sprintf( okcell, "%d <span style='color:var(--pmuted)'>(%d%%)</span>", cs->ecmok, (cs->ecmok*100)/cs->ecmaccepted);
			else sprintf( okcell, "%d", cs->ecmok);
			char b[480] = "";
			if (cs->option.dcw.cak7) strcat(b, "<br><span class='badge-blue'>CAK7</span>");
#ifdef DCWSWAP
			if (cs->option.dcw.swap) strcat(b, "<br><span class='badge-blue'>SWAP</span>");
#endif
			if (cs->option.dcw.cycleengine) strcat(b, "<br><span class='badge-green'>CYCLE</span>");
			if (cs->option.dcw.halfrotate) strcat(b, "<br><span class='badge-green'>HALFROTATE</span>");
			if (cs->option.dcw.arbiter) strcat(b, "<br><span class='badge-yellow'>ARBITER</span>");
			if (cs->option.dcw.agree>1) strcat(b, "<br><span class='badge-yellow'>AGREE</span>");
			if (cs->option.dcw.pacing) strcat(b, "<br><span class='badge-gray'>PACING</span>");
			if (cs->option.dcw.rawlog) strcat(b, "<br><span class='badge-gray'>RAWLOG</span>");
			if (cs->option.dcw.dcwlog) strcat(b, "<br><span class='badge-gray'>DCWLOG</span>");
			if (cs->option.dcw.lastcwon_nok) strcat(b, "<br><span class='badge-gray'>LASTCWONNOK</span>");
			if (cs->option.dcw.silentnok) strcat(b, "<br><span class='badge-gray'>SILENT_NOK</span>");
			if (cs->option.fallowcacheex) strcat(b, "<br><span class='badge-green'>CACHEEX</span>");
			if (cs->option.ecmfilter.enable) strcat(b, cs->option.ecmfilter.mode?"<br><span class='badge-green'>ECM DROP</span>":"<br><span class='badge-gray'>ECM LOGONLY</span>");
			if (cs->ecmlen[0]) strcat(b, "<br><span class='badge-gray'>ECM LEN</span>");
			sprintf( filtcell, "%s", b[0]? (b+4) : " <span class='badge-gray'>no filters</span>");
		}
		else { sprintf( profcell, "<span style='color:var(--pmuted)'>no profile</span>"); sprintf( okcell, "--"); sprintf( filtcell, " <span class='badge-gray'>--</span>"); }

		char rdcell[512];
		int nreaders = pkg_count_readers(pkg_table[i].caid, pkg_table[i].ident, rdcell, sizeof(rdcell));
		char rdc[32];
		sprintf( rdc, "<b>%d</b>", nreaders );

		// Description: info do ident no CCcam.providers + nota
		char desc[512];
		char *pid = providerID( pkg_table[i].caid, pkg_table[i].ident );
		if (pid) {
			if (pkg_table[i].note[0]) sprintf( desc, "%s (%s)", pid, pkg_table[i].note);
			else strcpy( desc, pid );
		}
		else {
			if (pkg_table[i].note[0]) sprintf( desc, "%s [%s]", pkg_table[i].note, pkg_table[i].sat);
			else sprintf( desc, "[%s]", pkg_table[i].sat);
		}

		sprintf( http_buf, "<tr class=alt%d><td>%s</td><td>%04X</td><td>%06X</td><td style='font-size:11px;color:var(--pmuted)'>%s</td><td style='font-size:12px;'>%s</td><td style='font-size:12px;'>%s</td><td style='font-size:11px;'>%s</td><td style='font-size:12px;'>%s</td></tr>",
			alt, pkg_table[i].name, pkg_table[i].caid, pkg_table[i].ident, desc, profcell, okcell, filtcell, rdc);
		tcp_writestr(tcpbuf, sock, http_buf);
	}
	tcp_writestr(tcpbuf, sock, "</table></div>");
}

#endif







#include "bmsearch.c"

static int find_tool(const char *name, char *out, int outsz);
static void resolve_cfg_path(const char *name, char *out, int outsz);

// v1.6 EDITOR LINHA-A-LINHA: helpers (so Servers.cfg / Clients.cfg)
static int editor_get_filename(int index, char *fname, int fname_sz, int *noeditor);
extern char *base64_pdecode(const char *in, char *out);

// aplica uma accao de linha (toggle/del/edit/add) e grava o ficheiro
static int editor_line_apply(int index, const char *action, int lineno, const char *value)
{
	char fname[512];
	int noeditor;
	if (!editor_get_filename(index, fname, sizeof(fname), &noeditor)) return 0;
	const char *b = strrchr(fname, '/');
	const char *base = b ? b+1 : fname;
	if (strcmp(base,"Servers.cfg") && strcmp(base,"Clients.cfg")) return 0;
	if (noeditor) return 0;

	FILE *in = fopen(fname, "r");
	if (!in) return 0;
	fseek(in, 0, SEEK_END);
	long fsz = ftell(in);
	fseek(in, 0, SEEK_SET);
	if (fsz < 0) fsz = 0;
	if (fsz > 512*1024) fsz = 512*1024;
	char *buf = malloc(fsz+16);
	if (!buf) { fclose(in); return 0; }
	int rd = (int)fread(buf, 1, fsz, in);
	fclose(in);
	buf[rd] = 0;

	if (!strcmp(action,"lineadd")) {
		size_t bl = strlen(buf), vl = strlen(value);
		char *nb = malloc(bl + vl + 8);
		if (!nb) { free(buf); return 0; }
		memcpy(nb, buf, bl);
		if (bl && buf[bl-1]!='\n') nb[bl++] = '\n';
		memcpy(nb+bl, value, vl);
		nb[bl+vl] = '\n';
		nb[bl+vl+1] = 0;
		free(buf); buf = nb;
	}
	else {
		char *lp = buf;
		int ln = 1;
		while (ln < lineno) {
			char *e = strchr(lp, '\n');
			if (!e) { free(buf); return 0; }
			lp = e+1; ln++;
		}
		char *line_start = lp;
		char *e = strchr(lp, '\n');
		char *line_end = e ? e : (lp + strlen(lp));
		int prefix = line_start - buf;
		const char *suffix_start = (line_end[0]=='\n') ? line_end+1 : line_end;
		int suffix = strlen(suffix_start);

		if (!strcmp(action,"linetoggle")) {
			char *s = line_start;
			while (*s==' ' || *s=='\t') s++;
			if (*s=='#') {
				char *t = s+1;
				while (*t==' ' || *t=='\t') t++;
				memmove(s, t, strlen(t)+1);
			}
			else {
				memmove(s+2, s, strlen(s)+1);
				s[0] = '#'; s[1] = ' ';
			}
		}
		else {
			int newlen = (!strcmp(action,"linedel")) ? 0 : (int)strlen(value);
			char *nb = malloc(prefix + newlen + suffix + 4);
			if (!nb) { free(buf); return 0; }
			memcpy(nb, buf, prefix);
			int pos = prefix;
			if (newlen) {
				memcpy(nb+pos, value, newlen);
				pos += newlen;
				nb[pos++] = '\n';
			}
			memcpy(nb+pos, suffix_start, suffix+1);
			free(buf); buf = nb;
		}
	}

	FILE *out = fopen(fname, "w");
	if (!out) { free(buf); return 0; }
	fwrite(buf, 1, strlen(buf), out);
	fclose(out);
	free(buf);
	return 1;
}

void http_send_editor(int sock, http_request *req, int index)
{
	char http_buf[2048];
	struct tcp_buffer_data tcpbuf;
	tcp_init(&tcpbuf);
	tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok) );
	tcp_write(&tcpbuf, sock, http_html, strlen(http_html) );
	tcp_write(&tcpbuf, sock, http_head, strlen(http_head) );

	// ===== ACTIONS (ajax) =====
	char *str_action = isset_get( req, "action");
	if (str_action && !strcmp(str_action,"reloadchinfo")) {
		read_chinfo( &cfg );
		mlogf(LOGINFO, DBG_HTTP, " http: channelinfo reloaded from disk\n");
		http_send_text(sock, "<span class='success'>OK</span>");
		return;
	}
	if (str_action && !strcmp(str_action,"reread")) {
		free_filenames( &cfg );
		reread_config( &cfg );
		check_config( &cfg );
		cfg_set_id_counters( &cfg );
		lite_load();
		ipblock_load();
		mlogf(LOGINFO, DBG_HTTP, " http: config reread from disk\n");
		http_send_text(sock, "<span class='success'>OK</span>");
		return;
	}

	// v1.6 ACTIONS LINHA-A-LINHA (ajax): toggle/del/edit/add em Servers.cfg/Clients.cfg
	if (str_action && (!strncmp(str_action,"linetoggle",10) || !strncmp(str_action,"linedel",7)
		|| !strncmp(str_action,"lineedit",8) || !strncmp(str_action,"lineadd",7))) {
		char *f = isset_get(req, "file");
		char *l = isset_get(req, "line");
		char *b64 = isset_get(req, "b64");
		int fi = f ? atoi(f) : 0;
		int li = l ? atoi(l) : 0;
		char value[1024];
		value[0] = 0;
		if (b64 && *b64) base64_pdecode(b64, value);
		if (editor_line_apply(fi, str_action, li, value)) {
			mlogf(LOGINFO, DBG_HTTP, " http: %s ficheiro %d linha %d\n", str_action, fi, li);
			free_filenames( &cfg );
			reread_config( &cfg );
			check_config( &cfg );
			cfg_set_id_counters( &cfg );
			lite_load();
			ipblock_load();
			http_send_text(sock, "<span class='success'>OK</span>");
		}
		else http_send_text(sock, "<span class='miss'>ERROR</span>");
		return;
	}

	if (str_action && !strcmp(str_action,"updatechinfo")) {
		static uint32_t lastupdatechinfo = 0;
		uint32_t now = GetTickCount();
		if (lastupdatechinfo && ((now-lastupdatechinfo)<300000)) {
			http_send_text(sock, "<span class='miss'>Wait 5 minutes between updates</span>");
			return;
		}
		lastupdatechinfo = now;
		char tool[512];
		char chinfo[512];
		if (find_tool("tools_update_channelinfo.py", tool, sizeof(tool))) {
			resolve_cfg_path("CCcam.channelinfo", chinfo, sizeof(chinfo));
			sprintf( http_buf, "python3 %s --apply --out \"%s\" >/var/tmp/chinfo_update.log 2>&1 &", tool, chinfo);
			system(http_buf);
			mlogf(LOGINFO, DBG_HTTP, " http: channelinfo update iniciado (KingOfSat) -> %s\n", chinfo);
			http_send_text(sock, "<span class='success'>OK</span>");
		}
		else http_send_text(sock, "<span class='miss'>Tool not found (tools_update_channelinfo.py)</span>");
		return;
	}

	sprintf( http_buf, html_title, cfg.http.title, "Editor"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	tcp_write(&tcpbuf, sock, http_link, strlen(http_link) );
	tcp_write(&tcpbuf, sock, http_style, strlen(http_style) );
	tcp_write(&tcpbuf, sock, http_javascript, strlen(http_javascript) );
	tcp_write(&tcpbuf, sock, http_head_, strlen(http_head_) );
	tcp_writestr(&tcpbuf, sock, "<body onload=\"document.getElementById('submitbutton').disabled=false;\">");
	tcp_write_menu(&tcpbuf, sock,PAGE_EDITOR);
	//
	int i;
	struct filename_data *fs = cfg.files;
	for( i =0; i<index; i++) {
		if (!fs) break;
		fs = fs->next;
	}
	if ( (i!=index)||(!fs) ) return;
	char fname[512];
	strcpy( fname, fs->name );
	int noeditor = fs->noeditor;
	//
	if ( (req->type==HTTP_POST) && !noeditor ) {
		// Check Content-Type
		char *content = isset_header(req, "Content-Type");
		if (!content) {
			mlogf(LOGERROR,getdbgflag(DBG_HTTP,0,0)," Invalid form\n");
			return;
		}
		// Parse Content-type
		if ( memcmp(content,"multipart/form-data",19) ) {
			mlogf(LOGERROR,getdbgflag(DBG_HTTP,0,0)," Invalid Content-type\n");
			return;
		}
		// Get ';'
		while (*content!=';') {
			if (*content==0)  {
				mlogf(LOGERROR,getdbgflag(DBG_HTTP,0,0)," Invalid header data\n");
				return;
			}
			content++;
		}
		content++;
		// Skip Spaces
		while (*content==' ') content++;
		// Get Boundry
		if ( memcmp(content,"boundary",8) ) {
			mlogf(LOGERROR,getdbgflag(DBG_HTTP,0,0)," Invalid Content-type\n");
			return;
		}
		// Get '='
		while (*content!='=') {
			if (*content==0)  {
				mlogf(LOGERROR,getdbgflag(DBG_HTTP,0,0)," Invalid header data\n");
				return;
			}
			content++;
		}
		content++;
		// Skip Spaces
		while (*content==' ') content++;
		// Get Boundary Value
		char boundary[255];
		char endboundary[255];
		sprintf( boundary, "--%s", content);
		sprintf( endboundary, "\r\n--%s", content);

		// search for boundary in file
		content = req->dbf.data;

		content = (char*) boyermoore_horspool_memmem( (uint8_t*)content, req->dbf.datasize, (uint8_t*)boundary, strlen(boundary) );
		if (content) {
			content += strlen(boundary);
			if ( *content=='\r' && *(content+1)=='\n' ) {
				content+=2;
				// Get Content-Disposition
				// Content-Disposition: form-data; name="textedit"
				char *p = content;
				while (*p!='\r') p++;
				if ( *p=='\r' && *(p+1)=='\n' && *(p+2)=='\r' && *(p+3)=='\n' ) { // Good
					*p=0;
					char *pdata = p+4;
					// search for next boundary
					char *end = (char*)boyermoore_horspool_memmem( (uint8_t*)pdata, req->dbf.datasize-(pdata-(char*)req->dbf.data), (uint8_t*)endboundary, strlen(endboundary) );
					if (end && end>pdata) {
						*end = 0;
						// save
						FILE *cfgfd = fopen( fname, "w");
						if (!cfgfd) {
							sprintf( http_buf, "<h2>Error opening file '%s'</h2>", fname);
						}
						else {
							int k;
							for (k=0;k<end-pdata;k++)
							{
								if ( ( *(pdata+k)=='\r' ) && ( (k+1) < (end-pdata) ) ) {
									if ( *(pdata+k+1) =='\n' ) {
										k++;
									}
								}
								fwrite( pdata+k,1,1,cfgfd);
							}
							fclose(cfgfd);
							sprintf( http_buf, "<script type=\"text/JavaScript\"><!--\nsetTimeout(\"location.href = '/editor%d';\",3000);\n--></script>\n<h3><center>file '%s' is Successfully Saved</center></h3>", index, fname);
						}
						tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					}
				}
			}
		}
		tcp_flush(&tcpbuf, sock);
		// aplicar alteracoes imediatamente (sem restart)
		mlogf(LOGINFO, DBG_HTTP, " http: config saved '%s' - reloading config...\n", fname);
		free_filenames( &cfg );
		reread_config( &cfg );
		check_config( &cfg );
		cfg_set_id_counters( &cfg );
		lite_load();
		ipblock_load();
	}
	else {

		tcp_writestr(&tcpbuf, sock, "<div class=stat-section style='margin:10px 0'> <input type=button class='sbutton' value='Load Channel Info' title='Reloads /var/etc/CCcam.channelinfo from disk (your own file)' onclick=\"imgrequest('/editor?action=reloadchinfo',this)\">&nbsp;<span style='font-size:11px;'>parses your CCcam.channelinfo without a restart</span><br><input type=button class='sbutton' value='Update Channel Info' title='Updates CCcam.channelinfo from KingOfSat (active feeds only)' onclick=\"imgrequest('/editor?action=updatechinfo',this)\">&nbsp;<span style='font-size:11px;'>rebuilds CCcam.channelinfo from KingOfSat and reloads it automatically</span></div>");

		tcp_writestr(&tcpbuf, sock, "<form enctype=\"multipart/form-data\" method=\"post\">");

		tcp_writestr(&tcpbuf, sock, "<span style='float:right'><select onchange=\"window.location=this.value\" style='width:250px;'>");
		struct filename_data *fs = cfg.files;
		int i =0;
		while (fs) {
			if (!fs->noeditor) {
				if (i==index) sprintf( http_buf, "<option value=\"/editor%d\" selected>%s</option>",i, fs->name);
				else sprintf( http_buf, "<option value=\"/editor%d\">%s</option>",i, fs->name);
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
			i++;
			fs = fs->next;
		}
		tcp_writestr(&tcpbuf, sock, "</select></span>");

		sprintf( http_buf, "<input type=submit id='submitbutton' value=\"Save '%s'\" disabled><br>",fname);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );

		// v1.6 EDITOR LINHA-A-LINHA (so Servers.cfg / Clients.cfg)
		{
			const char *bb = strrchr(fname, '/');
			const char *bbase = bb ? bb+1 : fname;
			if (!strcmp(bbase,"Servers.cfg") || !strcmp(bbase,"Clients.cfg")) {
				FILE *fd = fopen(fname, "r");
				if (fd) {
					tcp_writestr(&tcpbuf, sock, "<div class='stat-section' style='margin:10px 0'><b>Line by line</b> (ON/OFF, edit, delete)<table width='100%'>");
					char lbuf[2048];
					int ln = 0;
					static const char *pref[] = { "N:","C:","L:","F:","USER:","CACHE:","CACHEEX","CS378X","CAMD35","MG:",
						"#N:","#C:","#L:","#F:","#USER:","#CACHE:","#CACHEEX","#CS378X","#CAMD35","#MG:","# N:","# C:","# L:","# F:","# USER:" };
					while (fgets(lbuf, sizeof(lbuf), fd)) {
						ln++;
						char *s = lbuf;
						while (*s==' ' || *s=='\t') s++;
						int isentry = 0;
						int pi;
						for (pi=0; pi<(int)(sizeof(pref)/sizeof(pref[0])); pi++)
							if (!strncmp(s, pref[pi], strlen(pref[pi]))) { isentry = 1; break; }
						if (!isentry) continue;
						char *e = s + strlen(s);
						while (e>s && (e[-1]=='\n'||e[-1]=='\r')) { e--; *e=0; }
						int on = (s[0]!='#');
						char esc[2048];
						int wi = 0;
						char *c;
						for (c=s; *c && wi<2000; c++) {
							if (*c=='"') { memcpy(esc+wi,"&quot;",6); wi+=6; }
							else if (*c=='<') { memcpy(esc+wi,"&lt;",4); wi+=4; }
							else if (*c=='>') { memcpy(esc+wi,"&gt;",4); wi+=4; }
							else if (*c=='&') { memcpy(esc+wi,"&amp;",5); wi+=5; }
							else esc[wi++] = *c;
						}
						esc[wi] = 0;
						sprintf( http_buf, "<tr><td><button class='sbutton' style='%s' onclick=\"imgrequest('/editor?action=linetoggle&file=%d&line=%d',this)\">%s</button></td>"
							"<td style='width:100%%'><input id='ledit%d' style='width:100%%' value=\"%s\"></td>"
							"<td><button class='sbutton' onclick=\"imgrequest('/editor?action=lineedit&file=%d&line=%d&b64='+btoa(document.getElementById('ledit%d').value),this)\">SAVE</button></td>"
							"<td><button class='sbutton' onclick=\"imgrequest('/editor?action=linedel&file=%d&line=%d',this)\">DEL</button></td></tr>",
							on?"background:#2e7d32;color:#fff;border-color:#2e7d32":"background:#c62828;color:#fff;border-color:#c62828", index, ln, on?"ON":"OFF",
							ln, esc, index, ln, ln, index, ln);
						tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					}
					fclose(fd);
					sprintf( http_buf, "<tr><td></td><td><input id='ladd' style='width:100%%' placeholder='new line: C: host port user pass { ... }'></td>"
						"<td colspan='2'><button class='sbutton' onclick=\"imgrequest('/editor?action=lineadd&file=%d&b64='+btoa(document.getElementById('ladd').value),this)\">ADD</button></td></tr>",
						index);
					tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
					tcp_writestr(&tcpbuf, sock, "</table></div>");
				}
			}
		}

		if (!noeditor) {
			FILE *fd = fopen(fname, "r");
			if (fd) {
				tcp_writestr(&tcpbuf, sock, "<center><textarea cols=\"40\" wrap=\"off\" rows=\"9\" spellcheck=\"false\" name=\"textedit\">");
				while( !feof(fd) ) {
					int len = fread(http_buf, 1, sizeof(http_buf), fd);
					if (len<=0) break;
					tcp_write(&tcpbuf, sock, http_buf, len );
				}
				fclose(fd);
				sprintf( http_buf, "</textarea></center></form>");
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
			else {
				sprintf( http_buf, "<br>Cant open file '%s'", fname);
				tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
			}
		}
		// footer (igual as outras pages)
		{
			time_t nowt = time(NULL);
			struct tm *lt = localtime(&nowt);
			char fbuf[256];
			snprintf(fbuf, sizeof(fbuf), "<div class='home-footer'><span class='hf-ver'>MultiCS r1000 v"VERSION_STR" - All Rights Reserved - Sharillas@2026</span> <span class='hf-ver' style='font-size:10px;color:var(--pmuted)'>| server time: %02d:%02d:%02d</span></div>", lt->tm_hour, lt->tm_min, lt->tm_sec);
			tcp_writestr(&tcpbuf, sock, fbuf);
		}
		tcp_writestr(&tcpbuf, sock, "</body></html>");
		tcp_flush(&tcpbuf, sock);
	}
}


// ============================================================
// CONFIGURATIONS: pagina unica com Iptables (1a div) + Edit Config (2a div)
// ============================================================

// ficheiros extra editaveis (whitelist do upload) mesmo que nao estejam
// registados no parse (FILE directives) - sao lidos/gravados de /var/etc/
static const char *editor_extra_files[] = {
	"multics.cfg","profiles.cfg","CCcam.channelinfo","CCcam.providers","CCcam.lite",
	"Clients.cfg","Servers.cfg",
	"blocked_ips.cfg", NULL };

// o nome (basename) ja esta registado na lista do parse?
static int editor_in_cfgfiles(const char *name)
{
	struct filename_data *fs = cfg.files;
	while (fs) {
		const char *b = strrchr(fs->name, '/');
		const char *base = b ? b+1 : fs->name;
		if (!strcmp(base, name)) return 1;
		fs = fs->next;
	}
	return 0;
}

// procura uma ferramenta python: pasta do binario -> /opt/multics -> /var/etc
static int find_tool(const char *name, char *out, int outsz)
{
	char exe[512];
	int n = readlink("/proc/self/exe", exe, sizeof(exe)-1);
	if (n>0) {
		exe[n]=0;
		char *sl = strrchr(exe,'/');
		if (sl) {
			snprintf(out, outsz, "%.*s/%s", (int)(sl-exe), exe, name);
			if (!access(out, F_OK)) return 1;
		}
	}
	snprintf(out, outsz, "/opt/multics/%s", name);
	if (!access(out, F_OK)) return 1;
	snprintf(out, outsz, "/var/etc/%s", name);
	if (!access(out, F_OK)) return 1;
	return 0;
}

// resolve o caminho REAL de um ficheiro de config (basename) a partir
// da config em execucao - funciona com qualquer layout (-C /emu/multics/...)
// ordem: ficheiros especiais -> lista do parse (INCLUDE/FILE) -> pasta do multics.cfg
static void resolve_cfg_path(const char *name, char *out, int outsz)
{
	const char *wanted = NULL;
	if (!strcmp(name,"multics.cfg")) wanted = config_file;
	else if (!strcmp(name,"CCcam.channelinfo")) wanted = cfg.channelinfo_file;
	else if (!strcmp(name,"CCcam.providers")) wanted = cfg.providers_file;
	else if (!strcmp(name,"CCcam.lite")) wanted = cfg.lite_file;
	else if (!strcmp(name,"blocked_ips.cfg")) wanted = cfg.blockedip_file;
	else if (!strcmp(name,"ip2country.csv")) wanted = cfg.ip2country_file;
	else if (!strcmp(name,"multics.css")) wanted = cfg.stylesheet_file;
	if (wanted && wanted[0]) {
		snprintf(out, outsz, "%s", wanted);
		return;
	}
	struct filename_data *fs = cfg.files;
	while (fs) {
		const char *b = strrchr(fs->name, '/');
		const char *base = b ? b+1 : fs->name;
		if (!strcmp(base, name)) {
			snprintf(out, outsz, "%s", fs->name);
			return;
		}
		fs = fs->next;
	}
	const char *sl = strrchr(config_file, '/');
	if (sl) snprintf(out, outsz, "%.*s/%s", (int)(sl-config_file), config_file, name);
	else snprintf(out, outsz, "%s", name);
}

// resolve o ficheiro do editor pelo index:
//   devolve 1 = ficheiro da lista do parse (index < n)
//   devolve 2 = ficheiro extra em /var/etc/ (index >= n)
//   devolve 0 = invalido
static int editor_get_filename(int index, char *fname, int fname_sz, int *noeditor)
{
	struct filename_data *fs = cfg.files;
	int n = 0;
	while (fs) { n++; fs = fs->next; }
	if (index < n) {
		fs = cfg.files;
		int k = 0;
		while (fs && k<index) { fs = fs->next; k++; }
		if (!fs) return 0;
		snprintf(fname, fname_sz, "%s", fs->name);
		if (noeditor) *noeditor = fs->noeditor;
		return 1;
	}
	int e = index - n;
	if (e>=0 && editor_extra_files[e]) {
		resolve_cfg_path(editor_extra_files[e], fname, fname_sz);
		if (noeditor) *noeditor = 0;
		return 2;
	}
	return 0;
}

// comenta as linhas indicadas (1-based) de um ficheiro, prefixando "# "
// linhas ja comentadas ficam como estao
static int config_comment_lines(const char *fname, const int *lines, int nlines)
{
	char tmpf[600];
	snprintf(tmpf, sizeof(tmpf), "%s.tmpfix", fname);
	FILE *in = fopen(fname, "r");
	if (!in) return -1;
	FILE *out = fopen(tmpf, "w");
	if (!out) { fclose(in); return -1; }
	char line[10240];
	int nb = 0;
	int k;
	while (fgets(line, sizeof(line), in)) {
		nb++;
		int bad = 0;
		for (k=0;k<nlines;k++) if (lines[k]==nb) { bad = 1; break; }
		if (bad) {
			char *p = line;
			while (*p==' '||*p=='\t') p++;
			if (*p && (*p!='#') && (*p!='\n') && (*p!='\r')) fputs("# ", out);
		}
		fputs(line, out);
	}
	fclose(in);
	fclose(out);
	cfg_keep_perms(fname, tmpf);
	rename(tmpf, fname);
	return 0;
}

// fragmento da div de edicao (select + save + textarea) - escreve num dyn_buffer
void http_send_editdiv(struct dyn_buffer *db, int index)
{
	char http_buf[2048];
	struct filename_data *fs;
	int i;
	int noeditor_ed = 0;
	char fname[512];
	int ftype = editor_get_filename(index, fname, sizeof(fname), &noeditor_ed);
	if (!ftype) { index = 0; ftype = editor_get_filename(0, fname, sizeof(fname), &noeditor_ed); }
	int noeditor = noeditor_ed;

	sprintf( http_buf, "<div class=stat-section style='margin:10px 0'><div class='cfgbtns'>"
		"<div class='cfgitem'><a class='sbutton' href='/configurations?action=clearsessions' title='Invalidates every session cookie (yours included) - everyone returns to the login page' onclick=\"return confirm('End ALL sessions? You will have to sign in again.')\">End all sessions</a></div>"
		"</div></div>");
	dynbuf_write( db, (unsigned char*)http_buf, strlen(http_buf) );

	sprintf( http_buf, "<form id='editform' enctype=\"multipart/form-data\" method=\"post\" action=\"/configurations?file=%d\">", index);
	dynbuf_write( db, (unsigned char*)http_buf, strlen(http_buf) );

	dynbuf_write( db, (unsigned char*)"<span style='float:right'><select onchange=\"loadEditor(this.value)\" style='width:250px;'>", strlen("<span style='float:right'><select onchange=\"loadEditor(this.value)\" style='width:250px;'>") );
	fs = cfg.files;
	i = 0;
	while (fs) {
		if (!fs->noeditor) {
			if (i==index) sprintf( http_buf, "<option value=\"/configurations?file=%d\" selected>%s</option>",i, fs->name);
			else sprintf( http_buf, "<option value=\"/configurations?file=%d\">%s</option>",i, fs->name);
			dynbuf_write( db, (unsigned char*)http_buf, strlen(http_buf) );
		}
		i++;
		fs = fs->next;
	}
		int e = 0;
	while (editor_extra_files[e]) {
		if (!editor_in_cfgfiles(editor_extra_files[e])) {
			char xp[512];
			resolve_cfg_path(editor_extra_files[e], xp, sizeof(xp));
			int x = i + e;
			if (x==index) sprintf( http_buf, "<option value=\"/configurations?file=%d\" selected>%s</option>",x, xp);
			else sprintf( http_buf, "<option value=\"/configurations?file=%d\">%s</option>",x, xp);
			dynbuf_write( db, (unsigned char*)http_buf, strlen(http_buf) );
		}
		e++;
	}
	dynbuf_write( db, (unsigned char*)"</select></span>", strlen("</select></span>") );

	sprintf( http_buf, "<input type=hidden id='edfileidx' value='%d'>", index);
	dynbuf_write( db, (unsigned char*)http_buf, strlen(http_buf) );
	sprintf( http_buf, "<input type=button id='submitbutton' value=\"Save '%s'\" onclick=\"saveEditor()\">&nbsp;<span id='savestatus'></span><br>",fname);
	dynbuf_write( db, (unsigned char*)http_buf, strlen(http_buf) );

	if (!noeditor) {
		FILE *fd = fopen(fname, "r");
		if (fd) {
			dynbuf_write( db, (unsigned char*)"<center><textarea cols=\"40\" wrap=\"off\" rows=\"9\" spellcheck=\"false\" name=\"textedit\">", strlen("<center><textarea cols=\"40\" wrap=\"off\" rows=\"9\" spellcheck=\"false\" name=\"textedit\">") );
			while( !feof(fd) ) {
				int len = fread(http_buf, 1, sizeof(http_buf), fd);
				if (len<=0) break;
				dynbuf_write( db, (unsigned char*)http_buf, len );
			}
			fclose(fd);
			sprintf( http_buf, "</textarea></center></form>");
			dynbuf_write( db, (unsigned char*)http_buf, strlen(http_buf) );
		}
		else {
			sprintf( http_buf, "<br>Cant open file '%s'", fname);
			dynbuf_write( db, (unsigned char*)http_buf, strlen(http_buf) );
		}
	}
}

void http_send_configurations(int sock, http_request *req)
{
	char http_buf[2048];
	int i;
	struct tcp_buffer_data tcpbuf;
	tcp_init(&tcpbuf);
	tcp_write(&tcpbuf, sock, http_replyok, strlen(http_replyok) );
	tcp_write(&tcpbuf, sock, http_html, strlen(http_html) );
	tcp_write(&tcpbuf, sock, http_head, strlen(http_head) );

	// ===== ACTIONS =====
	char *str_action = isset_get( req, "action");
	if (str_action && !strcmp(str_action,"clearsessions")) {
		http_session_clearall();
		mlogf(LOGINFO, DBG_HTTP, " http: todas as sessoes terminadas\n");
		http_send_redirect(sock, "/configurations");
		return;
	}
	if (str_action && !strcmp(str_action,"block")) {
		char *ip = isset_get( req, "ip");
		if (ip && ip[0]) {
			uint32_t ipv4 = inet_addr(ip);
			if (ipv4!=INADDR_NONE) ipblock_add(ipv4);
		}
		http_send_redirect(sock, "/configurations");
		return;
	}
	if (str_action && !strcmp(str_action,"unblock")) {
		char *ip = isset_get( req, "ip");
		if (ip && ip[0]) {
			uint32_t ipv4 = inet_addr(ip);
			if (ipv4!=INADDR_NONE) ipblock_del(ipv4);
		}
		http_send_redirect(sock, "/configurations");
		return;
	}
	if (str_action && !strcmp(str_action,"reloadchinfo")) {
		read_chinfo( &cfg );
		mlogf(LOGINFO, DBG_HTTP, " http: channelinfo reloaded from disk\n");
		http_send_text(sock, "<span class='success'>OK</span>");
		return;
	}
	if (str_action && !strcmp(str_action,"reread")) {
		free_filenames( &cfg );
		reread_config( &cfg );
		check_config( &cfg );
		cfg_set_id_counters( &cfg );
		lite_load();
		ipblock_load();
		mlogf(LOGINFO, DBG_HTTP, " http: config reread from disk\n");
		http_send_text(sock, "<span class='success'>OK</span>");
		return;
	}
	if (str_action && !strcmp(str_action,"updatechinfo")) {
		static uint32_t lastupdatechinfo = 0;
		uint32_t now = GetTickCount();
		if (lastupdatechinfo && ((now-lastupdatechinfo)<300000)) {
			http_send_text(sock, "<span class='miss'>Wait 5 minutes between updates</span>");
			return;
		}
		lastupdatechinfo = now;
		char tool[512];
		char chinfo[512];
		if (find_tool("tools_update_channelinfo.py", tool, sizeof(tool))) {
			resolve_cfg_path("CCcam.channelinfo", chinfo, sizeof(chinfo));
			sprintf( http_buf, "python3 %s --apply --out \"%s\" >/var/tmp/chinfo_update.log 2>&1 &", tool, chinfo);
			system(http_buf);
			mlogf(LOGINFO, DBG_HTTP, " http: channelinfo update iniciado (KingOfSat) -> %s\n", chinfo);
			http_send_text(sock, "<span class='success'>OK</span>");
		}
		else http_send_text(sock, "<span class='miss'>Tool not found (tools_update_channelinfo.py)</span>");
		return;
	}
	if (str_action && !strcmp(str_action,"editdiv")) {
		// so a div de edicao (sem refresh da pagina)
		int idx = 0;
		char *sf = isset_get( req, "file");
		if (sf) idx = atoi(sf);
		struct dyn_buffer db;
		dynbuf_init(&db, 16384);
		http_send_editdiv(&db, idx);
		http_send_answer(sock, req, "text/html", db.data, db.datasize);
		dynbuf_free(&db);
		return;
	}
	if (str_action && !strcmp(str_action,"upload")) {
		// upload de ficheiro de config (whitelist) para /var/etc/
		static const char *upload_whitelist[] = {
			"multics.cfg","profiles.cfg","CCcam.channelinfo","CCcam.providers","CCcam.lite",
			"Clients.cfg","Servers.cfg",
			"blocked_ips.cfg", NULL };
		char *fnameparam = isset_get( req, "file");
		int okname = 0;
		if (fnameparam) {
			int w = 0;
			while (upload_whitelist[w]) {
				if (!strcmp(upload_whitelist[w], fnameparam)) { okname = 1; break; }
				w++;
			}
		}
		if (!okname) {
			http_send_text(sock, "<span class='miss'>File not allowed</span>");
			return;
		}
		if (req->type==HTTP_POST) {
			char *content = isset_header(req, "Content-Type");
			if (content && !memcmp(content,"multipart/form-data",19)) {
				while (*content!=';') { if (*content==0) break; content++; }
				if (*content==';') {
					content++;
					while (*content==' ') content++;
					if (!memcmp(content,"boundary",8)) {
						while (*content!='=') { if (*content==0) break; content++; }
						if (*content=='=') {
							content++;
							while (*content==' '||*content=='\t') content++;
							char boundary[255];
							char endboundary[255];
							sprintf( boundary, "--%s", content);
							sprintf( endboundary, "\r\n--%s", content);
							char *p = req->dbf.data;
							p = (char*) boyermoore_horspool_memmem( (uint8_t*)p, req->dbf.datasize, (uint8_t*)boundary, strlen(boundary) );
							if (p) {
								p += strlen(boundary);
								if ( *p=='\r' && *(p+1)=='\n' ) {
									p += 2;
									char *h = p;
									while ( !(h[0]=='\r'&&h[1]=='\n'&&h[2]=='\r'&&h[3]=='\n') ) {
										if (h[0]==0) break;
										h++;
									}
									char *pdata = h+4;
									char *end = (char*) boyermoore_horspool_memmem( (uint8_t*)pdata, req->dbf.datasize-(pdata-(char*)req->dbf.data), (uint8_t*)endboundary, strlen(endboundary) );
									if (end && end>pdata) {
										char fname[512];
										resolve_cfg_path( fnameparam, fname, sizeof(fname) );
										char tmpsave[600];
										sprintf( tmpsave, "%s.tmp", fname );
										FILE *fd = fopen( tmpsave, "wb");
										if (fd) {
											fwrite( pdata, 1, end-pdata, fd );
											fclose(fd);
											cfg_keep_perms( fname, tmpsave );
											char backup[600];
											sprintf( backup, "%s.bak-%ld", fname, (long)time(NULL) );
											if (rename( fname, backup )) { unlink(tmpsave); sprintf( http_buf, "<center><h3><span class='failed'>ERROR: no permission on '%s'</span></h3><p>Run the build as root or grant permissions:<br>chmod 666 \"%s\"</p></center>", fname, fname); http_send_text(sock, http_buf); return; }
											if (rename( tmpsave, fname )) { rename( backup, fname ); sprintf( http_buf, "<center><h3><span class='failed'>ERROR: could not save '%s'</span></h3><p>The previous file was restored.</p></center>", fname); http_send_text(sock, http_buf); return; }
										mlogf(LOGINFO, DBG_HTTP, " http: upload '%s' (%d bytes, backup %s)\n", fname, (int)(end-pdata), backup);
										// reler e apanhar erros de parse deste ficheiro
										char oldpass[64];
										strcpy( oldpass, cfg.http.pass );
										int err0 = g_config_errors;
										g_cfg_err_nb = 0; // reset do historico (so interessa este reload)
										free_filenames( &cfg );
										reread_config( &cfg );
										check_config( &cfg );
										cfg_set_id_counters( &cfg );
										lite_load();
										ipblock_load();
										// password do admin mudou? termina todas as sessoes
										if ( strcmp(oldpass, cfg.http.pass) ) {
											mlogf(LOGINFO, DBG_HTTP, " http: password alterada - sessoes invalidadas\n");
											http_session_clearall();
										}
										int badlines[MAX_CFG_ERRS];
											int nbad = 0;
											int e;
											for (e=0; e<g_cfg_err_nb; e++) {
												if (!strcmp(g_cfg_errs[e].file, fname) && (g_cfg_errs[e].line>0)) {
													int dup = 0;
													int b;
													for (b=0;b<nbad;b++) if (badlines[b]==g_cfg_errs[e].line) dup=1;
													if (!dup && (nbad<MAX_CFG_ERRS)) badlines[nbad++] = g_cfg_errs[e].line;
												}
											}
											int errs = g_config_errors - err0;
											int rollback = 0;
											if (nbad>0) {
												// comentar as linhas com erro e reler (opcoes default ficam ativas)
												if (!config_comment_lines(fname, badlines, nbad)) {
													mlogf(LOGWARNING, DBG_HTTP, " http: upload '%s': %d linha(s) com erro comentadas\n", fname, nbad);
													g_cfg_err_nb = 0;
													free_filenames( &cfg );
													reread_config( &cfg );
													check_config( &cfg );
													cfg_set_id_counters( &cfg );
													lite_load();
													ipblock_load();
													// ainda ha erros neste ficheiro?
													for (e=0; e<g_cfg_err_nb; e++) {
														if (!strcmp(g_cfg_errs[e].file, fname)) { rollback = 1; break; }
													}
												}
											}
											else if (errs>0) {
												// erros noutros ficheiros (includes) - o parse ignora as linhas e usa defaults
												mlogf(LOGWARNING, DBG_HTTP, " http: upload '%s': %d erro(s) de config noutros ficheiros (linhas ignoradas, defaults ativos)\n", fname, errs);
											}
											if (rollback) {
												char invalid[600];
												sprintf( invalid, "%s.invalid-%ld", fname, (long)time(NULL) );
												rename( fname, invalid );
												rename( backup, fname );
												mlogf(LOGERROR, DBG_HTTP, " http: upload '%s' REJEITADO (erros de parse) - restaurado '%s', enviado para '%s'\n", fname, backup, invalid);
												free_filenames( &cfg );
												reread_config( &cfg );
												check_config( &cfg );
												cfg_set_id_counters( &cfg );
												lite_load();
												ipblock_load();
											}
											// resposta
											if (rollback) sprintf( http_buf, "<center><h3>Upload rejected</h3><p>The file has config errors that could not be fixed.<br>The previous file was restored and the build keeps running.<br>The uploaded file was kept as '%s.invalid-*' so you can fix it.</p><p><a href='/configurations'>Back to Settings</a></p></center>", fname);
											else if (nbad>0) sprintf( http_buf, "<center><h3>Upload accepted</h3><p>%d line(s) with errors were commented out automatically.<br>The default options stay active for those lines.</p><p><a href='/configurations'>Back to Settings</a></p></center>", nbad);
											else if (errs>0) sprintf( http_buf, "<center><h3>Upload accepted (with warnings)</h3><p>%d config error(s) in other files - those lines were ignored<br>and the default options stay active (no crash).</p><p><a href='/configurations'>Back to Settings</a></p></center>", errs);
											else sprintf( http_buf, "<center><h3>Upload accepted</h3><p>Config reloaded without errors.</p><p><a href='/configurations'>Back to Settings</a></p></center>");
											http_send_text(sock, http_buf);
											return;
										}
										else {
											sprintf( http_buf, "<center><h3><span class='failed'>ERROR: no write permission for '%s'</span></h3><p>Run the build as root or grant permissions:<br>chmod 666 \"%s\"</p><p><a href='/configurations'>Back to Settings</a></p></center>", fname, fname);
											http_send_text(sock, http_buf);
											return;
										}
									}
								}
							}
						}
					}
				}
			}
		}
		http_send_redirect(sock, "/configurations");
		return;
	}

	// ===== ficheiro selecionado =====
	int index = 0;
	char *str_file = isset_get( req, "file");
	if (str_file) index = atoi(str_file);
	int noeditor_ed2 = 0;
	char fname[512];
	int ftype = editor_get_filename(index, fname, sizeof(fname), &noeditor_ed2);
	if (!ftype) { index = 0; ftype = editor_get_filename(0, fname, sizeof(fname), &noeditor_ed2); }
	int noeditor = noeditor_ed2;

	// ===== POST multipart (save) =====
	if ( (req->type==HTTP_POST) && !noeditor ) {
		char *content = isset_header(req, "Content-Type");
		if (content && !memcmp(content,"multipart/form-data",19)) {
			while (*content!=';') { if (*content==0) break; content++; }
			if (*content==';') {
				content++;
				while (*content==' ') content++;
				if (!memcmp(content,"boundary",8)) {
					while (*content!='=') { if (*content==0) break; content++; }
					if (*content=='=') {
						content++;
						while (*content==' '||*content=='\t') content++;
						char boundary[255];
						char endboundary[255];
						sprintf( boundary, "--%s", content);
						sprintf( endboundary, "\r\n--%s", content);
						char *p = req->dbf.data;
						p = (char*) boyermoore_horspool_memmem( (uint8_t*)p, req->dbf.datasize, (uint8_t*)boundary, strlen(boundary) );
						if (p) {
							p += strlen(boundary);
							if ( *p=='\r' && *(p+1)=='\n' ) {
								p += 2;
								char *h = p;
								while ( !(h[0]=='\r'&&h[1]=='\n'&&h[2]=='\r'&&h[3]=='\n') ) {
									if (h[0]==0) break;
									h++;
								}
								char *pdata = h+4;
								char *end = (char*) boyermoore_horspool_memmem( (uint8_t*)pdata, req->dbf.datasize-(pdata-(char*)req->dbf.data), (uint8_t*)endboundary, strlen(endboundary) );
								if (end && end>pdata) {
									char tmpsave[600];
									sprintf( tmpsave, "%s.tmp", fname );
									FILE *cfgfd = fopen( tmpsave, "w");
									if (cfgfd) {
										int k;
										for (k=0;k<end-pdata;k++) {
											if ( ( *(pdata+k)=='\r' ) && ( (k+1) < (end-pdata) ) ) {
												if ( *(pdata+k+1) =='\n' ) k++;
											}
											fwrite( pdata+k,1,1,cfgfd);
										}
										fclose(cfgfd);
										cfg_keep_perms( fname, tmpsave );
										if (!rename( tmpsave, fname )) {
											sprintf( http_buf, "<script type=\"text/JavaScript\"><!--\nsetTimeout(\"location.href = '/configurations?file=%d';\",3000);\n--></script>\n<h3><center>file '%s' is Successfully Saved</center></h3>", index, fname);
											tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
										}
										else {
											unlink(tmpsave);
											sprintf( http_buf, "<h3><center><span class='failed'>ERROR: could not save '%s' (rename failed - permissions?)</span><br><br>Run the build as root or grant permissions:<br>chmod 666 \"%s\"</center></h3>", fname, fname);
											tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
										}
									}
									else {
										sprintf( http_buf, "<h3><center><span class='failed'>ERROR: no write permission for '%s'</span><br><br>Run the build as root or grant permissions:<br>chmod 666 \"%s\"</center></h3>", fname, fname);
										tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
									}
								}
							}
						}
					}
				}
			}
		}
	tcp_flush(&tcpbuf, sock);
	// aplicar alteracoes imediatamente (sem restart)
	mlogf(LOGINFO, DBG_HTTP, " http: config saved '%s' - reloading config...\n", fname);
	{
		char oldpass[64];
		strcpy( oldpass, cfg.http.pass );
		free_filenames( &cfg );
		reread_config( &cfg );
		check_config( &cfg );
		cfg_set_id_counters( &cfg );
		lite_load();
		ipblock_load();
		if ( strcmp(oldpass, cfg.http.pass) ) {
			mlogf(LOGINFO, DBG_HTTP, " http: password alterada - sessoes invalidadas\n");
			http_session_clearall();
		}
	}
	return;
}

	// ===== PAGE =====
	sprintf( http_buf, html_title, cfg.http.title, "Settings"); tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	tcp_write(&tcpbuf, sock, http_link, strlen(http_link) );
	tcp_write(&tcpbuf, sock, http_style, strlen(http_style) );
	tcp_write(&tcpbuf, sock, http_javascript, strlen(http_javascript) );
	tcp_writestr(&tcpbuf, sock, "\n<script type='text/javascript'>");
	tcp_writestr(&tcpbuf, sock, "\nfunction start()\n{\n	 document.getElementById('submitbutton').disabled=false;\n}");
	tcp_writestr(&tcpbuf, sock, "\nfunction saveEditor()\n{\n	var f=document.getElementById('editform');\n	if(!f)return;\n	var s=document.getElementById('savestatus');\n	if(s)s.innerHTML='<span class=busy>Saving...</span>';\n	var x=new XMLHttpRequest();\n	x.open('POST',f.action,true);\n	x.onreadystatechange=function()\n	{\n		if(x.readyState==4){\n			var m='';\n			if(x.status==200){\n				var t=x.responseText;\n				if(t.indexOf('Successfully Saved')>=0)m='<span class=success>Saved successfully.</span>';\n				else if(t.indexOf('ERRO')>=0){var em=t.match(/ERRO[^<]*/);m='<span class=failed>'+(em?em[0]:'Could not save')+'</span>';}\n				else m='<span class=failed>Unexpected response from the server</span>';\n			}else m='<span class=failed>HTTP error '+x.status+'</span>';\n			if(s)s.innerHTML=m;\n			setTimeout(function(){\n				var idx=document.getElementById('edfileidx');\n				var d=document.getElementById('editsection');\n				if(d&&idx){\n					var x2=new XMLHttpRequest();\n					x2.open('GET','/configurations?action=editdiv&file='+idx.value+'&t='+new Date().getTime(),true);\n					x2.onreadystatechange=function(){if(x2.readyState==4&&x2.status==200)d.innerHTML=x2.responseText;};\n					x2.send(null);\n				}\n			},1500);\n		}\n	};\n	x.send(new FormData(f));\n}");
	tcp_writestr(&tcpbuf, sock, "\nfunction loadEditor(url)\n{\n	var f = url.split('file=')[1];\n	var x = new XMLHttpRequest();\n	x.open('GET','/configurations?action=editdiv&file='+f+'&t='+new Date().getTime(),true);\n	x.onreadystatechange=function()\n	{\n		if (x.readyState==4 && x.status==200) {\n			var d=document.getElementById('editsection');\n			if (d) d.innerHTML = x.responseText;\n			var b=document.getElementById('submitbutton');\n			if (b) b.disabled = false;\n		}\n	};\n	x.send(null);\n}");
	tcp_writestr(&tcpbuf, sock, "\n</script>\n");
	tcp_write(&tcpbuf, sock, http_head_, strlen(http_head_) );
	tcp_writestr(&tcpbuf, sock, "<body onload=\"start();\">");
	tcp_write_menu(&tcpbuf, sock, PAGE_CONFIGURATIONS);
	tcp_writestr(&tcpbuf, sock, "<div id='mainDiv'>");

	// ---- DIV 0: Iptables ---- (v1.51: o Upload Configs foi removido)
	tcp_writestr(&tcpbuf, sock, "<div class=stat-section style='margin:10px 0'>");
	tcp_writestr(&tcpbuf, sock, "<h3 class=stitle >Block IP</h3><div class=stat-value><form method='GET' action='/configurations'><input type='hidden' name='action' value='block'>IP Address: <input type='text' name='ip' placeholder='192.168.1.100' style='width:200px;margin-right:8px'><input type='submit' value='Block IP'></form></div>");
	tcp_writestr(&tcpbuf, sock, "</div>");
	sprintf( http_buf, "<div class=stat-section style='margin:10px 0'><h3 class=stitle >Blocked IPs (%d)</h3>", ipblock_count);
	tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	if (cfg.blockedip_file[0]) {
		sprintf( http_buf, "<div class=stat-value>File: <b>%s</b><br></div>", cfg.blockedip_file);
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
	tcp_writestr(&tcpbuf, sock, "<table class=maintable><tr><th>IP</th><th>Country</th><th>Blocked since</th><th>Actions</th></tr>");
	for (i=0; i<ipblock_count; i++) {
		char *pc = getcountrycodebyip(ipblock_list[i].ip);
		char country[64] = "-";
		if (pc) {
			char *n = getcountryname(pc);
			snprintf(country, sizeof(country), "<img src='/flag_%s.gif' title='%s'> %s", pc, n?n:pc, pc);
		}
		uint32_t blk = (GetTickCount()-ipblock_list[i].time)/1000;
		sprintf( http_buf, "<tr><td>%s</td><td>%s</td><td>%02ud %02d:%02d:%02d</td><td><a href='/configurations?action=unblock&ip=%s' class='btn-del'>Unblock</a></td></tr>",
			(char*)ip2string(ipblock_list[i].ip), country,
			blk/(3600*24), (blk/3600)%24, (blk/60)%60, blk%60,
			(char*)ip2string(ipblock_list[i].ip));
		tcp_write(&tcpbuf, sock, http_buf, strlen(http_buf) );
	}
	if (!ipblock_count)
		tcp_writestr(&tcpbuf, sock, "<tr><td colspan=4 style='text-align:center;color:var(--pmuted)'>No blocked IPs</td></tr>");
	tcp_writestr(&tcpbuf, sock, "</table></div>");

	// ---- DIV 2: Edit Config (div com id para refresh ajax) ----
	tcp_writestr(&tcpbuf, sock, "<div id='editsection'>");
	{
		struct dyn_buffer db;
		dynbuf_init(&db, 16384);
		http_send_editdiv(&db, index);
		tcp_write(&tcpbuf, sock, db.data, db.datasize );
		dynbuf_free(&db);
	}
	tcp_writestr(&tcpbuf, sock, "</div>");

	// footer adicionado pelo JS (fora do mainDiv)
	tcp_writestr(&tcpbuf, sock, "</div></body></html>");
	tcp_flush(&tcpbuf, sock);
}


#include "base64.c"

struct connect_data {
	int sock;
	uint32_t ip;
};

void *gererClient(struct connect_data *param)
{
	int sock = param->sock;
	uint32_t ip = param->ip;
	free(param);

	http_request req;

	struct pollfd pfd;
	pfd.fd = sock;
	pfd.events = POLLIN | POLLPRI;
	int retval = poll(&pfd, 1, 2000);

	//printf("\n*Connexion de %s(%d)\n", tt, sock); // print pid
	dynbuf_init(&req.dbf, 1024);

	if ( retval>0 )
	if ( pfd.revents & (POLLIN|POLLPRI) ) 
	if ( parse_http_request(sock, &req) ) {
		req.sock = sock;
		req.ip = ip;

		int auth=0;
		if ( (req.type==HTTP_GET)||(req.type==HTTP_POST) ) {
			// LOGIN PAGE (sem auth)
			if (!strcmp(req.path,"/login")) {
				if (req.type==HTTP_POST) http_login_submit(sock,&req);
				else {
					char *str_action = isset_get( &req, "action");
					if (str_action && !strcmp(str_action,"logout")) http_logout(sock,&req);
					else {
						// ja autenticado? vai direto para o dashboard
						char *token = http_get_cookie(&req, "multics_session");
						if (http_session_check(token)) {
							dynbuf_free(&req.dbf);
							http_send_redirect(sock, "/dashboard");
							close(sock);
							return NULL;
						}
						char *err = isset_get( &req, "error");
						http_send_login(sock,&req, err?1:0);
					}
				}
				dynbuf_free(&req.dbf);
				close(sock);
				return NULL;
			}
			// ASSETS publicos (usados pela pagina de login)
			if (!strcmp(req.path,"/customjs.js")) {
				if (strlen(cfg.javascript_file)) http_send_file(sock, &req, "text/javascript", cfg.javascript_file);
				else http_send_answer(sock, &req, "text/javascript", java_file, strlen(java_file));
				dynbuf_free(&req.dbf);
				close(sock);
				return NULL;
			}
			if (!strcmp(req.path,"/style.css")) {
				if (strlen(cfg.stylesheet_file)) http_send_file(sock, &req, "text/css", cfg.stylesheet_file);
				else http_send_answer(sock, &req, "text/css", style_css, strlen(style_css));
				dynbuf_free(&req.dbf);
				close(sock);
				return NULL;
			}
			// check for auth
			if (!cfg.http.user[0] || !cfg.http.pass[0]) auth = 1;
			else {
				int i;
				for(i=0; i<req.hdrcount; i++) {
					if( !strncmp(req.headers[i].name,"Authorization", 1024) ) {
						//printf("Authorization: %s\n", req.headers[i].value);
						//get auth type
						if (!memcmp(req.headers[i].value, "Basic ",6)) {
							// get encrypted login
							char pass[256];
							char realpass[256];
							base64_pdecode( &req.headers[i].value[6], pass);

							//mlogf(LOGDEBUG,0,"[ADMIN] Login Successful!");

							sprintf(realpass,"%s:%s", cfg.http.user, cfg.http.pass);
							if (!strncmp(pass,realpass,256)) auth=1;
						}
						break;
					}
				}
				// SESSION COOKIE
				if (!auth) {
					char *token = http_get_cookie(&req, "multics_session");
					if (http_session_check(token)) auth = 1;
				}
			}
			if ( auth ) {
				if (strcmp(req.path,"/")==0) http_send_index(sock,&req);
				else if (strcmp(req.path,"/dashboard")==0) http_send_index(sock,&req);
				else if (strcmp(req.path,"/debug")==0) {
					if (!cfg.http.show.nodebug) http_send_debug(sock,&req);
				}
				else if (strcmp(req.path,"/watchdog")==0) {
					http_send_watchdog(sock,&req);
				}
				else if (strcmp(req.path,"/verdict")==0) {
					http_send_verdict(sock,&req);
				}
				else if (strcmp(req.path,"/cs378x")==0) {
					http_send_cs378x(sock,&req);
				}
				else if (strcmp(req.path,"/cs378xclient")==0) {
					http_send_cs378x_client(sock,&req);
				}
				else if (strcmp(req.path,"/camd35")==0) {
					http_send_camd35(sock,&req);
				}
				else if (strcmp(req.path,"/camd35client")==0) {
					http_send_camd35_client(sock,&req);
				}
				else if (strcmp(req.path,"/profiles")==0) {
					if (!cfg.http.show.noprofiles) http_send_profiles(sock,&req);
				}
				else if (strcmp(req.path,"/profile")==0) {
					if (!cfg.http.show.noprofiles) http_send_profile(sock,&req);
				}
				else if (strcmp(req.path,"/newcamd")==0) {
					if (!cfg.http.show.nonewcamd) http_send_newcamd(sock,&req);
				}
				else if (strcmp(req.path,"/newcamdclient")==0) {
					if (!cfg.http.show.nonewcamd) http_send_newcamd_client(sock,&req);
				}
				else if (strcmp(req.path,"/servers")==0) {
					if (!cfg.http.show.noservers) http_send_servers(sock,&req);
				}
				else if (strcmp(req.path,"/chanhealth")==0) { // v1.70.27 CHANHEALTH
					http_send_chanhealth(sock,&req);
				}
				else if (strcmp(req.path,"/server")==0) {
					if (!cfg.http.show.noservers) http_send_server(sock,&req);
				}
				else if (strcmp(req.path,"/cache")==0) {
					if (!cfg.http.show.nocache) http_send_cache(sock,&req);
				}
				else if (strcmp(req.path,"/cachepeer")==0) {
					if (!cfg.http.show.nocache) http_send_cache_peer(sock,&req);
				}
#ifdef CCCAM_SRV
				else if (strcmp(req.path,"/cccam")==0) {
					if (!cfg.http.show.nocccam) http_send_cccam(sock,&req);
				}
				else if (strcmp(req.path,"/cccamclient")==0) {
					if (!cfg.http.show.nocccam) http_send_cccam_client(sock,&req);
				}
#endif
#ifdef CACHEEX
				else if (strcmp(req.path,"/cacheex")==0) {
					http_send_cacheex(sock,&req);
				}
#endif
				else if (strcmp(req.path,"/configurations")==0) {
					http_send_configurations(sock,&req);
				}
				else if (strcmp(req.path,"/editline")==0) {
					if (!cfg.http.show.noeditor) http_send_lineedit(sock,&req);
				}
				else if (strcmp(req.path,"/iptables")==0) {
					http_send_iptables(sock,&req);
				}
#ifdef MGCAMD_SRV
				else if (strcmp(req.path,"/mgcamd")==0) {
					if (!cfg.http.show.nomgcamd) http_send_mgcamd(sock,&req);
				}
				else if (strcmp(req.path,"/mgcamdclient")==0) {
					if (!cfg.http.show.nomgcamd) http_send_mgcamd_client(sock,&req);
				}
#endif
				else if (strcmp(req.path,"/restart")==0) {
					if (!cfg.http.show.norestart) http_send_restart(sock,&req);
				}
				else if ( !memcmp(req.path,"/editor",7) )  {
					if (!cfg.http.show.noeditor) {
						int index=0;
						if ( (req.path[7]>='0')&&(req.path[7]<='9') ) index = req.path[7] - '0';
						if ( (req.path[8]>='0')&&(req.path[8]<='9') ) index = (index*10) + (req.path[8]-'0');
						http_send_editor(sock,&req, index);
					}
				}
				else if (strcmp(req.path,"/style.css")==0) {
					if (strlen(cfg.stylesheet_file)) {
						http_send_file(sock, &req, "text/css", cfg.stylesheet_file);
					}
					else http_send_answer(sock, &req, "text/css", style_css, strlen(style_css));
				}                
                else if (strcmp(req.path,"/customjs.js")==0) {
					if (strlen(cfg.javascript_file)) {
						mlogf(LOGDEBUG,DBG_HTTP," http: send file %s\n",cfg.javascript_file);
						http_send_file(sock, &req, "text/javascript", cfg.javascript_file);
					}
					else {
						mlogf(LOGDEBUG,DBG_HTTP," http: send answer %s\n",java_file);
						http_send_answer(sock, &req, "text/javascript", java_file, strlen(java_file));
					}
				}                
				else if ( !memcmp(req.path,"/flag_",6) && !memcmp(req.path+8,".gif",4) ) {
					// check for code
					char code[3];
					code[0] = req.path[6];
					code[1] = req.path[7];
					code[2] = 0;
					int i;
					for(i=0; i<MAX_COUNTRY_IMAGES; i++) {
						if ( !strcmp(country_images[i].code, code) ) {
							http_send_image(sock, &req, country_images[i].data, country_images[i].len, "gif");
							break;
						}
					}
					if (i>=MAX_COUNTRY_IMAGES) http_send_image(sock, &req, country_images[0].data, country_images[0].len, "gif");
				}

				else {
					struct http_file_data *file = cfg.http.files;
					int found = 0;
					while (file) {
						if ( !strcmp(req.path,file->url) ) {
							http_send_file( sock, &req, file->mime, file->path);
							found = 1;
							break;
						}
						file = file->next;
					}
					if (!found) {
						if (!strcmp(req.path,"/favicon.ico")) http_send_image(sock, &req, (unsigned char*)http_favicon_svg, strlen(http_favicon_svg), "svg+xml");
						else http_send_notfound(sock);
					}
				}
			}
			else { // sem auth: redirect para /login (o popup Basic fica como fallback)
				struct tcp_buffer_data tcpbuf;
				char auth[1024];
				tcp_init(&tcpbuf);
				sprintf( auth, "HTTP/1.1 302 Found\r\nWWW-Authenticate: Basic realm=\"%s\"\r\nLocation: /login\r\nCache-Control: no-cache, no-store, must-revalidate\r\nConnection: close\r\n\r\n", cfg.http.title);
				tcp_write(&tcpbuf, sock, auth, strlen(auth) );
				tcp_flush(&tcpbuf, sock);
				//return;
			}
		}
	}

	dynbuf_free(&req.dbf);

	//printf("*Deconnexion de %s(%d)\n", tt, sock);

	if ( close(sock) ) mlogf(LOGERROR,getdbgflag(DBG_HTTP,0,0)," HTTP Server: socket close failed(%d)\n",sock);

	return NULL;
}



void *http_thread(void *param)
{
	int clientsock;
	struct sockaddr_in client_addr;
	socklen_t socklen = sizeof(client_addr);

	prctl(PR_SET_NAME,"HTTP Server",0,0,0);

	while (!prg.restart) {
		if (cfg.http.handle>0) {
			//pthread_mutex_lock(&prg.lockhttp);

			struct pollfd pfd;
			pfd.fd = cfg.http.handle;
			pfd.events = POLLIN | POLLPRI;
			int retval = poll(&pfd, 1, 3002);
			if ( retval>0 ) {
				if ( pfd.revents & (POLLIN|POLLPRI) ) {
					clientsock = accept(cfg.http.handle, (struct sockaddr*)&client_addr, /*(socklen_t*)*/&socklen);
					if ( clientsock<0 ) {
						mlogf(LOGERROR,getdbgflag(DBG_HTTP,0,0)," HTTP Server: Accept Error\n");
						break;
					}
					else {
						//SetSocketNoDelay(clientsock);
						pthread_t cli_tid;
						struct connect_data *newdata = malloc( sizeof(struct connect_data) );
						newdata->sock = clientsock; 
						newdata->ip = client_addr.sin_addr.s_addr;
						if (!create_thread(&cli_tid, (threadfn)gererClient, newdata)) {
							close(clientsock);
							free( newdata );
						}
					}
				}
			}
			else if (retval<0) {
				mlogf(LOGERROR,getdbgflag(DBG_HTTP,0,0)," THREAD HTTP: poll error %d(errno=%d)\n", retval, errno);
				usleep(99000);
			}
			//pthread_mutex_unlock(&prg.lockhttp);
			//usleep(10);
		} else usleep(100000);
	}// While

	mlogf(LOGINFO,getdbgflag(DBG_HTTP,0,0),"Exiting HTTP Thread\n");
	return NULL;
}

pthread_t http_tid;
int start_thread_http()
{
	create_thread(&http_tid, http_thread, NULL);
	return 0;
}








