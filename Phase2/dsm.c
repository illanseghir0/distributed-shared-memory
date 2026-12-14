#include "dsm_impl.h"
#include <stdio.h>
#include <sched.h>

static dsm_proc_t *procs = NULL;
/* volatile: the faulting thread waits for the communication thread to change the owner */
static volatile dsm_page_info_t table_page[PAGE_NUMBER];
static pthread_t comm_daemon;
/* one message at a time on the sockets: the faulting thread and the communication thread both send */
static pthread_mutex_t send_lock = PTHREAD_MUTEX_INITIALIZER;
static volatile int finalizing = 0;   /* dsm_finalize was called by this process */
static volatile int waiting_page = -1; /* page awaited by the faulting thread */
static int finalized_peers = 0;       /* number of DSM_FINALIZE received */

/* Ces deux variables sont utilisables  */
/* dans les programmes utilisateurs     */
int dsm_node_num;
int dsm_node_id;

/* indique l'adresse de debut de la page de numero numpage */
static char *num2address( int numpage )
{ 
   char *pointer = (char *)(BASE_ADDR+(numpage*(PAGE_SIZE)));
   
   if( pointer >= (char *)TOP_ADDR ){
      fprintf(stderr,"[%i] Invalid address !\n", dsm_node_id);
      return NULL;
   }
   else
      return pointer;
}

/* cette fonction permet de recuperer un numero de page */
/* a partir  d'une adresse  quelconque */
static int address2num( char *addr )
{
   return (((intptr_t)(addr - BASE_ADDR))/(PAGE_SIZE));
}

/* fonctions pouvant etre utiles */
static void dsm_change_info( int numpage,  dsm_page_owner_t owner)
{
   if ((numpage >= 0) && (numpage < PAGE_NUMBER)) {	
      if (owner >= 0 )
      table_page[numpage].owner = owner;
      return;
   }
   else {
      fprintf(stderr,"[%i] Invalid page number !\n", dsm_node_id);
      return;
   }
}

static dsm_page_owner_t get_owner( int numpage)
{
   return table_page[numpage].owner;
}


/* Allocation (= mapping) d'une nouvelle page */
static void dsm_map_page( int numpage )
{
   char *page_addr = num2address( numpage );
   /* MAP_FIXED: the page may come back to a process that already holds it as PROT_NONE */
   mmap(page_addr, PAGE_SIZE, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS | MAP_FIXED, -1, 0);
   return ;
}

/* Changement de la protection d'une page */
static void dsm_protect_page( int numpage , int prot)
{
   char *page_addr = num2address( numpage );
   mprotect(page_addr, PAGE_SIZE, prot);
   return;
}

static void dsm_unmap_page( int numpage )
{
   char *page_addr = num2address( numpage );
   munmap(page_addr, PAGE_SIZE);
   return;
}

/* Envoi d'un message complet (type + en-tete [+ page]) d'un seul tenant */
static int send_msg(int dest, dsm_req_type_t type, int source, int page, int version, void *data)
{
   struct { dsm_req_type_t type; dsm_req_t req; } msg;
   memset(&msg, 0, sizeof(msg));
   msg.type = type;
   msg.req.source = source;
   msg.req.page_num = page;
   msg.req.version = version;

   pthread_mutex_lock(&send_lock);
   int ok = procs[dest].fd >= 0
         && write_(procs[dest].fd, &msg.type, sizeof(msg.type)) > 0
         && write_(procs[dest].fd, &msg.req, sizeof(msg.req)) > 0
         && (data == NULL || write_(procs[dest].fd, data, PAGE_SIZE) > 0);
   pthread_mutex_unlock(&send_lock);
   return ok ? 0 : -1;
}

/* HANDLERS pour dsm_comm_daemon */

static void handle_req(int peer)
{
   ssize_t n;
   dsm_req_t req;

   n = read_(procs[peer].fd, &req, sizeof(req));
   if (n <= 0) {
      close(procs[peer].fd);
      procs[peer].fd = -1;
      return;
   }

   int page = req.page_num;
   int requester = req.source;

   if (page < 0 || page >= PAGE_NUMBER) {
      fprintf(stderr, "[%d] DSM_REQ: invalid page %d\n", dsm_node_id, page);
      return;
   }

   /* La page a deja ete cedee : on transmet la demande au proprietaire connu */
   if (get_owner(page) != dsm_node_id) {
      send_msg(get_owner(page), DSM_REQ, requester, page, 0, NULL);
      return;
   }

   char *addr = num2address(page);
   if (addr == NULL) {
      fprintf(stderr, "[%d] DSM_REQ: num2address(%d) == NULL\n", dsm_node_id, page);
      return;
   }

   /* Changement de proprietaire d'abord : un acces local fait maintenant une demande */
   int version = table_page[page].version + 1;
   table_page[page].version = version;
   dsm_change_info(page, requester);
   dsm_protect_page(page, PROT_READ);

   for (int j = 0; j < dsm_node_num; j++) {
      if (j == dsm_node_id || j == requester) continue;
      send_msg(j, DSM_UPDATE, requester, page, version, NULL);
   }

   send_msg(requester, DSM_PAGE, dsm_node_id, page, version, addr);
   dsm_protect_page(page, PROT_NONE);
}



static void handle_page(int peer)
{
   ssize_t n;
   dsm_req_t header;

   n = read_(procs[peer].fd, &header, sizeof(header));
   if (n <= 0) {
      close(procs[peer].fd);
      procs[peer].fd = -1;
      return;
   }

   int page = header.page_num;
   if (page < 0 || page >= PAGE_NUMBER) {
      fprintf(stderr, "[%d] DSM_PAGE: invalid page %d\n", dsm_node_id, page);
      return;
   }

   char *addr = num2address(page);
   if (addr == NULL) {
      fprintf(stderr, "[%d] DSM_PAGE: num2address(%d) == NULL\n", dsm_node_id, page);
      return;
   }

   dsm_map_page(page);
   n = read_(procs[peer].fd, addr, PAGE_SIZE);
   if (n <= 0) {
      perror("read DSM_PAGE data");
      return;
   }

   table_page[page].version = header.version;
   dsm_change_info(page, dsm_node_id);

   /* Le thread en defaut de page doit voir qu'il est proprietaire avant qu'on cede */
   /* la page a nouveau, sinon il attendrait indefiniment sans redemander */
   while (waiting_page == page)
      sched_yield();
}


static void handle_update(int peer)
{
    ssize_t   n;
    dsm_req_t upd;

    n = read_(procs[peer].fd, &upd, sizeof(upd));
    if (n <= 0) {
        close(procs[peer].fd);
        procs[peer].fd = -1;
        return;
    }

    int page      = upd.page_num;
    int new_owner = upd.source;

    if (page < 0 || page >= PAGE_NUMBER) {
        fprintf(stderr, "[%d] DSM_UPDATE: invalid page %d\n",
                dsm_node_id, page);
        return;
    }

    /* Les mises a jour de pairs differents peuvent arriver dans le desordre : */
    /* on ignore celles qui sont plus anciennes que ce qu'on sait deja */
    if (upd.version <= table_page[page].version || new_owner == dsm_node_id)
        return;

    table_page[page].version = upd.version;
    dsm_change_info(page, new_owner);
}


static void handle_finalize(int peer)
{
   dsm_req_t unused;
   if (read_(procs[peer].fd, &unused, sizeof(unused)) <= 0) {
      close(procs[peer].fd);
      procs[peer].fd = -1;
   }
   /* Le pair a fini mais garde sa connexion : il sert encore ses pages */
   finalized_peers++;
}


static void *dsm_comm_daemon( void *arg)
{
   struct pollfd pfds[PAGE_NUMBER];
   int rank_idx[PAGE_NUMBER];
   int i;

   /* On sert les pages tant qu'un processus (nous compris) peut encore en demander */
   while (!(finalizing && finalized_peers == dsm_node_num - 1)) {
      int nfds = 0;

      for (i = 0; i < dsm_node_num; i++) {
         if (i == dsm_node_id) continue;
         if (procs[i].fd < 0) continue;

         pfds[nfds].fd      = procs[i].fd;
         pfds[nfds].events  = POLLIN;
         pfds[nfds].revents = 0;
         rank_idx[nfds]     = i;
         nfds++;
      }

      /* timeout : verifie regulierement si dsm_finalize a ete appele */
      int ret = poll(pfds, nfds, 100);
      if (ret < 0) {
         if (errno == EINTR) continue;
         perror("poll in dsm_comm_daemon");
         break;
      }

      for (int k = 0; k < nfds && ret > 0; k++) {
         if (!pfds[k].revents) continue;   /* POLLIN, ou POLLHUP/POLLERR : read_ echoue et on ferme */
         ret--;

         int fd   = pfds[k].fd;
         int peer = rank_idx[k];

         dsm_req_type_t type;
         ssize_t n = read_(fd, &type, sizeof(type));
         if (n <= 0) {
            close(fd);
            procs[peer].fd = -1;
            continue;
         }

         switch (type) {
         case DSM_REQ:
            handle_req(peer);
            break;
         case DSM_PAGE:
            handle_page(peer);
            break;
         case DSM_UPDATE:
            handle_update(peer);
            break;
         case DSM_FINALIZE:
            handle_finalize(peer);
            break;
         default:
            fprintf(stderr, "[%d] Unknown DSM message type %d from %d\n", dsm_node_id, (int)type, peer);
            break;
         }
      }
   }

   return NULL;
}

static void dsm_handler( void* addr )
{
   char *fault = (char *)addr;

   if (fault < (char *)BASE_ADDR || fault >= (char *)TOP_ADDR) {
      printf("[%i] WRONG  ACCESS (outside DSM)\n", dsm_node_id);
      abort();
   }

   int page = address2num(fault);
   if (page < 0 || page >= PAGE_NUMBER) {
      printf("[%i] WRONG ACCESS addr = %p page = %d\n",
             dsm_node_id, addr, page);
      abort();
   }

   int owner = get_owner(page);

   if (owner == dsm_node_id) {
      void *page_addr = num2address(page);
      if (page_addr != NULL) {
         if (mprotect(page_addr, PAGE_SIZE, PROT_READ | PROT_WRITE) < 0) {
            perror("mprotect in dsm_handler");
            printf("[%i] Unable restoring protection page %d\n",
                   dsm_node_id, page);
            abort();
         }
         return;
      } else {
         printf("[%i] dsm_handler: num2address(%d) returned NULL\n",
                dsm_node_id, page);
         abort();
      }
   }


   if (owner < 0 ) {
      printf("[%i] dsm_handler: invalid owner %d for page %d owner < 0\n",dsm_node_id, owner, page);
      abort();
   }
    if (owner >= dsm_node_num ) {
      printf("[%i] dsm_handler: invalid owner %d for page %d owner >= dsm_node_num\n",dsm_node_id, owner, page);
      abort();
   }
    if (procs == NULL) {
      printf("[%i] dsm_handler: invalid owner %d for page %d procs == NULL\n",dsm_node_id, owner, page);
      abort();
   }
    if (procs[owner].fd < 0) {
      printf("[%i] dsm_handler: invalid owner %d for page %d procs[owner].fd < 0\n",dsm_node_id, owner, page);
      abort();
   }

   waiting_page = page;
   if (send_msg(owner, DSM_REQ, dsm_node_id, page, 0, NULL) < 0) {
      perror("send DSM_REQ in dsm_handler");
      abort();
   }

   /* Attente de la page : le thread de communication change le proprietaire a sa reception */
   while (get_owner(page) != dsm_node_id) {
      sched_yield();
   }
   waiting_page = -1;

   return;
}

/* traitant de signal adequat */
static void segv_handler(int sig, siginfo_t *info, void *context)
{
   /* A completer */

   /* adresse qui a provoque une erreur */
   void  *addr = info->si_addr;
   
   if ((addr >= (void *)BASE_ADDR) && (addr < (void *)TOP_ADDR)){
      dsm_handler(addr);
   } else {
      /* SIGSEGV normal : ne rien faire*/
      abort();
   }
}

static void dsm_reset_page(int numpage)
{
   char *page_addr = (char *)num2address( numpage );
   memset(page_addr,0,PAGE_SIZE);
   return ;
}


/* Seules ces deux dernieres fonctions sont visibles et utilisables */
/* dans les programmes utilisateurs de la DSM                       */
char *dsm_init(int argc, char *argv[])
{   
   /* Recuperation de la valeur des variables d'environnement */
   /* DSMEXEC_RANKNUM et DSMEXEC_RANKID */
   const char * rank_num = getenv( "DSMEXEC_RANKNUM" );
   if(rank_num == NULL)
   {
      fprintf(stdout,"DSMEXEC_RANKNUM is not defined\n");
      abort();
   }

   const char * rank_id = getenv( "DSMEXEC_RANKID" );
   if(rank_id == NULL)
   {
      fprintf(stdout,"DSMEXEC_RANKID is not defined\n");
      abort();
   }

   /* et affectation des variables dsm_node_num et dsm_node_id */
   dsm_node_num = atoi(rank_num);
   dsm_node_id = atoi(rank_id);
   if(dsm_node_num <= 0)
   {
      fprintf(stdout,"Invalid dsm_node_num(<=0)\n");
      abort();
   }
   if(dsm_node_id < 0 || dsm_node_id >= dsm_node_num)
   {
      fprintf(stdout,"Invalid dsm_node_id(<=0|>=dsm_node_num)\n");
      abort();
   }

   /* Recuperation de l'adresse IP ou du nom de machine */
   /* et du numero de port */
   /* Ces informations sont aussi passees sous forme */
   /* de variables d'environnement */
   char *dsm_master_hostname = getenv( "DSMEXEC_HOSTNAME" );
   if(dsm_master_hostname == NULL)
   {
      fprintf(stdout,"DSMEXEC_HOSTNAME is not defined\n");
      abort();
   }

   char *dsm_master_port = getenv( "DSMEXEC_PORTNUM" );
   if(dsm_master_port == NULL)
   {
      fprintf(stdout,"DSMEXEC_PORTNUM is not defined\n");
      abort();
   }

   if(strlen(dsm_master_hostname) <= 0)
   {
      fprintf(stdout,"Invalid dsm_master_hostname(strlen <=0)\n");
      abort();
   }
   if(atoi(dsm_master_port) <= 0)
   {
      fprintf(stdout,"Invalid dsm_master_port(<=0)\n");
      abort();
   }
   /* Connexion au processus dsmexec en utilisant des deux infos */
   int dsm_master_fd = handle_connect(dsm_master_hostname,dsm_master_port);

   /* Creation de la socket d'ecoute pour etablir les connexions */
   /* avec les autres processus applicatifs utilisant la dsm */
   int dsm_port = 0;
   int dsm_fd = socket_creation(&dsm_port,0);

   /* Envoi des infos de connexion au processus dsmexec */
   /* (structure de type proc_conn_info_t) */
   /* Cette structure est opaque pour dsmexec */
   /* donc il faut : 1- envoyer la taille */
   /*                2- envoyer la structure proprement dite */  
   /* On ecoute sur la socket d'ecoute, avant d'annoncer le port */
   /* (sinon un pair rapide peut se connecter trop tot et etre refuse) */
   if((listen(dsm_fd, SOMAXCONN)) == -1) 
	{
		perror("Could not listen\n");
		exit(EXIT_FAILURE);
	}

   send_conexion_info(dsm_port, dsm_master_fd, dsm_node_id);

   /* Allocation du tableau procs */
   dsm_proc_t* dsm_proc_array = (dsm_proc_t*)malloc(dsm_node_num*sizeof(dsm_proc_t));
   if(!dsm_proc_array)
   {
      perror("Could not malloc dsm_proc_array\n");
		exit(EXIT_FAILURE);
   }
   procs = dsm_proc_array;

   /* Recuperation des infos de connexion des autres processus */
   /* Ces informations sont envoyees par dsmexec */
   /* ce sont des structures de type proc_conn_info_t */
   recive_conexion_info(dsm_proc_array,dsm_node_num,dsm_master_fd);

   /* initialisation des connexions */ 
   /* avec les autres processus : sequence connect/accept */
   init_interconection(dsm_node_num,dsm_node_id,dsm_proc_array,dsm_fd);

   /* Allocation des pages en tourniquet */
   for(int index = 0; index < PAGE_NUMBER; index ++){	
      if ((index % dsm_node_num) == dsm_node_id)
         dsm_map_page(index);	     
      dsm_change_info( index, index % dsm_node_num);
   }

   /* mise en place du traitant de SIGSEGV */
   struct sigaction act;
   memset(&act, 0, sizeof(act));
   sigemptyset(&act.sa_mask);
   act.sa_flags = SA_SIGINFO; 
   act.sa_sigaction = segv_handler;
   sigaction(SIGSEGV, &act, NULL);
   signal(SIGPIPE, SIG_IGN);   /* un pair qui ferme sa socket ne doit pas tuer le processus */
   
   /* creation du thread de communication           */
   /* ce thread va attendre et traiter les requetes */
   /* des autres processus                          */
   pthread_create(&comm_daemon, NULL, dsm_comm_daemon, NULL);
   
   /* Adresse de début de la zone de mémoire partagée */
   return ((char *)BASE_ADDR);
}

void dsm_finalize( void )
{
   /* prevenir les autres processus : on ne demandera plus de page */
   for (int j = 0; j < dsm_node_num; j++) {
      if (j != dsm_node_id) send_msg(j, DSM_FINALIZE, dsm_node_id, 0, 0, NULL);
   }

   /* terminer *correctement* le thread de communication : */
   /* il continue a servir nos pages jusqu'a ce que tous les processus aient fini */
   finalizing = 1;
   pthread_join(comm_daemon, NULL);

   /* fermer proprement les connexions avec les autres processus */
   for (int j = 0; j < dsm_node_num; j++) {
      if (procs[j].fd >= 0) close(procs[j].fd);
   }
   free(procs);
   procs = NULL;
   return;
}

