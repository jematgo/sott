/*
  Taller de Costura - Sistema integral (UN SOLO ARCHIVO)
  Reglas cubiertas (según tu pedido):
  - Admin pide usuario + contraseña (preestablecidos).
  - Buscar clientes por nombre/apellido y por teléfono.
  - Reportes: en pantalla por defecto. Export CSV (Excel) solo si se elige opción aparte.
  - Productos: Circular, Cilindros, Paneles, Telones, Banderas.
  - Metraje de rollos NO fijo: se usa entidad LOTE de tela (cada compra puede tener metraje y costo distintos).
  - Al terminar un pedido:
      - descuenta tela por FIFO en lotes,
      - calcula costo real de tela (según lotes consumidos),
      - registra pago por producción del costurero,
      - incrementa contador de trabajos.
  - Sector de gastos generales: hilo, elastico, bolsas, traslados, etc.
  - Reporte TRIMESTRAL: costo total + costo por producto (incluye tela + mano de obra + gastos generales).
    Los gastos generales se prorratean por cantidad de trabajos terminados en el trimestre.

  Compilar (PowerShell):
    gcc .\main.c -o .\taller.exe
  Ejecutar:
    .\taller.exe
*/

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <errno.h>
#include <stdbool.h>
#include <stdint.h>

/* =========================
   CREDENCIALES ADMIN
   ========================= */
#define ADMIN_USER "admin"
#define ADMIN_PASS "1234"   /* Cambiala */

/* =========================
   ARCHIVOS (1 binario por entidad)
   ========================= */
#define PATH_CONFIG         "config.dat"
#define PATH_CLIENTES       "clientes.dat"
#define PATH_PEDIDOS        "pedidos.dat"
#define PATH_TELAS          "telas.dat"
#define PATH_TELA_LOTES     "tela_lotes.dat"     /* compras por lote (metraje variable) */
#define PATH_COSTUREROS     "costureros.dat"
#define PATH_DISENADORES    "disenadores.dat"
#define PATH_GASTOS         "gastos.dat"         /* gastos generales: hilo, elastico, bolsas, traslados */
#define PATH_PAGOS_COSTURA  "pagos_costura.dat"
#define PATH_EXPORT_CSV     "reporte_trimestral.csv"

/* =========================
   LIMITES
   ========================= */
#define MAX_NOMBRE  60
#define MAX_TEL     25
#define MAX_EMAIL   60
#define MAX_OBS     220
#define MAX_IMG     200
#define MAX_TELA    60
#define MAX_COLOR   40
#define MAX_CAT     40
#define MAX_DESC    120

/* =========================
   ENUMS
   ========================= */
typedef enum {
  ROL_ADMIN = 1,
  ROL_COSTURERO = 2,
  ROL_DISENADOR = 3,
  ROL_CLIENTE = 4,
  ROL_VENDEDOR = 5
} Rol;

typedef enum {
  EST_EN_ESPERA = 1,
  EST_EN_PROCESO = 2,
  EST_TERMINADO = 3,
  EST_ENTREGADO = 4
} EstadoPedido;

/* =========================
   TIPOS PRODUCTO (FIJO)
   ========================= */
typedef struct { int id; const char* nombre; } TipoProducto;

const TipoProducto TIPOS[] = {
  {1, "Circular"},
  {2, "Cilindros"},
  {3, "Paneles"},
  {4, "Telones"},
  {5, "Banderas"}
};

/* Contexto de la aplicacion: rutas y constantes dinámicas */
typedef struct {
  const char* path_config;
  
  const char* path_clientes;
  const char* path_pedidos;
  const char* path_telas;
  const char* path_tela_lotes;
  const char* path_costureros;
  const char* path_disenadores;
  const char* path_gastos;
  const char* path_pagos_costura;
  const char* path_export_csv;

  const TipoProducto* tipos;
  int tipos_count;
} AppContext;

/* helper: inicializa AppContext con valores por defecto (basados en los #define actuales)
   Nota: no elimina las macros; esto permite migrar por fases.
*/
void appcontext_init(AppContext* ctx) {
  if (!ctx) return;
  ctx->path_config = PATH_CONFIG;
  ctx->path_clientes = PATH_CLIENTES;
  ctx->path_pedidos = PATH_PEDIDOS;
  ctx->path_telas = PATH_TELAS;
  ctx->path_tela_lotes = PATH_TELA_LOTES;
  ctx->path_costureros = PATH_COSTUREROS;
  ctx->path_disenadores = PATH_DISENADORES;
  ctx->path_gastos = PATH_GASTOS;
  ctx->path_pagos_costura = PATH_PAGOS_COSTURA;
  ctx->path_export_csv = PATH_EXPORT_CSV;

  /* por ahora, dejamos el arreglo TIPOS existente como fuente hasta migrarlo completamente */
  ctx->tipos = TIPOS;
  ctx->tipos_count = (int)(sizeof(TIPOS)/sizeof(TIPOS[0]));
}

/* =========================
   MODELOS
   ========================= */
typedef struct {
  int ultimoIdCliente;
  int ultimoIdPedido;
  int ultimoIdTela;
  int ultimoIdTelaLote;
  int ultimoIdCosturero;
  int ultimoIdDisenador;
  int ultimoIdGasto;
  int ultimoIdPagoCostura;
  int totalTrabajosTerminados;
} Config;

typedef struct {
  int idCliente;
  char* nombre;
  char* telefono;
  char* email;
  time_t fechaAlta;
} Cliente;

typedef struct {
  int idTela;
  char nombre[MAX_TELA];
  char color[MAX_COLOR];
  time_t fechaAlta;
  int activo; /* 1 si */
} Tela;

/* Cada compra es un lote con metraje variable y costo variable.
   Se consume por FIFO para calcular costo real de tela. */
typedef struct {
  int idLote;
  int idTela;
  time_t fechaCompra;
  float metrosComprados;
  float metrosRestantes;
  float costoTotal; /* costo del lote completo */
} TelaLote;

typedef struct {
  int idCosturero;
  char nombre[MAX_NOMBRE];
  char telefono[MAX_TEL];
  float pagoPorTrabajo;
  int trabajosTerminados;
  time_t fechaAlta;
  int activo;
} Costurero;

typedef struct {
  int idDisenador;
  char nombre[MAX_NOMBRE];
  char telefono[MAX_TEL];
  time_t fechaAlta;
  int activo;
} Disenador;

/* Gasto general: hilo/elastico/bolsas/traslados/etc */
typedef struct {
  int idGasto;
  time_t fecha;
  char categoria[MAX_CAT];
  char descripcion[MAX_DESC];
  float monto;
} Gasto;

/* Pago por producción */
typedef struct {
  int idPago;
  time_t fecha;
  int idCosturero;
  int idPedido;
  float monto;
} PagoCostura;

typedef struct {
  int idPedido;
  int idCliente;
  int idTipoProducto;

  EstadoPedido estado;
  time_t fechaCreacion;
  time_t fechaUltimoCambio;

  float anchoCm, altoCm, profundoCm;
  char observaciones[MAX_OBS];

  int idDisenadorAsignado;
  char rutaImagenDiseno[MAX_IMG];

  int idCostureroAsignado;

  /* Tela usada y costo real calculado al terminar */
  int idTelaUsada;
  float metrosTelaUsados;
  float costoTelaReal; /* costo real (FIFO) */

  float precioCobrado;
  float pagado;
} Pedido;
/* =========================
   PROTOTIPOS
   ========================= */
/* UI */
void ui_clear(void);
void ui_line(void);
void ui_header(const char* title);
void ui_pause(void);
bool ui_confirm(const char* prompt);

/* Input */
bool read_line(char* out, size_t outSize, const char* prompt);
bool read_int_range(int* out, const char* prompt, int min, int max);
bool read_float_range(float* out, const char* prompt, float min, float max);

/* Util */
void time_to_str(time_t t, char* out, size_t outSize);
const char* estado_to_str(EstadoPedido e);
void mostrar_tipos_producto(void);
int str_contains_icase(const char* hay, const char* needle);

/* Fechas: trimestre */
void quarter_range(int year, int quarter, time_t* outStart, time_t* outEndExclusive);

/* Config */
Config config_default(void);
bool config_load(AppContext* ctx, Config* cfg);
bool config_save(AppContext* ctx, const Config* cfg);

/* Clientes */
bool cliente_crear(Cliente* c, int idNuevo);
void cliente_free(Cliente* c);
bool clientes_append(const char* path, const Cliente* c);
bool clientes_get_by_id(const char* path, int id, Cliente* out);
void clientes_buscar_por_nombre(const char* path);
void clientes_buscar_por_telefono(const char* path);

/* Telas */
bool tela_crear(Tela* t, int idNuevo);
bool telas_append(const Tela* t);
void telas_listar(void);
bool telas_get_by_id(int idTela, Tela* out, long* outPosBytes);
bool telas_update_inplace(long posBytes, const Tela* t);

/* Lotes de tela */
bool lote_crear(TelaLote* l, int idNuevo, int idTela);
bool lotes_append(const TelaLote* l);
void lotes_listar_por_tela(int idTela);
float tela_stock_total(int idTela);
bool consumir_tela_fifo(int idTela, float metros, float* outCostoReal); /* modifica lotes.dat */

/* Costureros */
bool costurero_crear(Costurero* c, int idNuevo);
bool costureros_append(const Costurero* c);
void costureros_listar(void);
bool costureros_get_by_id(int id, Costurero* out, long* outPosBytes);
bool costureros_update_inplace(long posBytes, const Costurero* c);

/* Diseñadores */
bool disenador_crear(Disenador* d, int idNuevo);
bool disenadores_append(const Disenador* d);
void disenadores_listar(void);
bool disenadores_get_by_id(int id, Disenador* out, long* outPosBytes);

/* Gastos */
bool gasto_crear(Gasto* g, int idNuevo);
bool gastos_append(const Gasto* g);
void gastos_listar(void);
float gastos_sumar_en_rango(time_t start, time_t endExclusive);

/* Pagos */
bool pago_costura_append(const PagoCostura* p);
float pagos_costura_sumar_en_rango(time_t start, time_t endExclusive);
void pagos_costura_listar_por_costurero(int idCosturero);

/* Pedidos */
bool pedido_crear(Pedido* p, int idNuevo, int idCliente);
bool pedidos_append(const Pedido* p);
bool pedidos_get_by_id(int idPedido, Pedido* out, long* outPosBytes);
bool pedidos_update_inplace(long posBytes, const Pedido* p);
void pedidos_listar_por_estado(EstadoPedido est);
void pedidos_listar_resumen(void);

/* Login */
int admin_login(void);

/* Menús */
void menu_admin(AppContext* ctx, Config* cfg);
void menu_costurero(AppContext* ctx, Config* cfg);
void menu_disenador(AppContext* ctx, Config* cfg);
void menu_cliente(AppContext* ctx, Config* cfg);
void menu_vendedor(AppContext* ctx, Config* cfg);

/* helper searches */
void costureros_buscar_por_nombre(void);
void disenadores_buscar_por_nombre(void);

/* cargar pedido sin login */
void cargar_pedido_rapido(AppContext* ctx, Config* cfg);

/* Flujos */
void admin_alta_cliente(AppContext* ctx, Config* cfg);
void admin_alta_pedido(AppContext* ctx, Config* cfg);
void admin_busquedas_clientes(AppContext* ctx);
void admin_telas_y_compras(AppContext* ctx, Config* cfg);
void admin_personal(AppContext* ctx, Config* cfg);
void admin_gastos(AppContext* ctx, Config* cfg);
void admin_reportes(AppContext* ctx, Config* cfg);

void costurero_tomar_pedido(AppContext* ctx, Config* cfg, int idCosturero);
void costurero_terminar_pedido(AppContext* ctx, Config* cfg, int idCosturero);
void costurero_ver_mis_pedidos(AppContext* ctx, int idCosturero);

void disenador_adjuntar_imagen(Config* cfg, int idDisenador);

void costurero_tomar_pedido(AppContext* ctx, Config* cfg, int idCosturero) {
  (void)ctx; (void)cfg; (void)idCosturero;
  ui_clear(); ui_header("COSTURERO - TOMAR PEDIDO");
  printf("Funcionalidad Tomar pedido (pendiente)\n"); ui_pause();
}

void costurero_terminar_pedido(AppContext* ctx, Config* cfg, int idCosturero) {
  (void)ctx; (void)cfg; (void)idCosturero;
  ui_clear(); ui_header("COSTURERO - TERMINAR PEDIDO");
  printf("Funcionalidad Terminar pedido (pendiente)\n"); ui_pause();
}

void costurero_ver_mis_pedidos(AppContext* ctx, int idCosturero) {
  (void)ctx; (void)idCosturero;
  ui_clear(); ui_header("MIS PEDIDOS");
  printf("Funcionalidad Ver mis pedidos (pendiente)\n"); ui_pause();
}


void cliente_consultar(const char* pathClientes);

/* Reporte trimestral */
void reporte_trimestral_pantalla(Config* cfg);
bool reporte_trimestral_export_csv(Config* cfg, const char* path);

/* =========================
   MAIN
   ========================= */
int main(void) {
  AppContext ctx;
  appcontext_init(&ctx);

  Config cfg;
  if (!config_load(&ctx, &cfg)) {
    printf("Error cargando/creando %s\n", ctx.path_config);
    return 1;
  }

  /* Pausa de iteración: confirmación del usuario */
  if (!ui_confirm("¿Desea continuar con la iteración?")) {
    printf("Operación cancelada por el usuario. Saliendo...\n");
    return 0;
  }

  while (1) {
    ui_clear();
    ui_header("SISTEMA TALLER COSTURA");
    printf("1) Vendedor\n");
    printf("2) Administrador\n");
    printf("3) Costurero\n");
    printf("4) Disenador\n");
    printf("5) Cliente\n");
    printf("6) Cargar pedido (sin login)\n");
    printf("0) Salir\n");
    ui_line();

    int rol = 0;
    if (!read_int_range(&rol, "Elegir rol: ", 0, 6)) return 1;
    if (rol == 0) break;

    if (rol == 1) {
      /* 1 = Vendedor (primera opcion mostrada) */
      menu_vendedor(&ctx, &cfg);
    } else if (rol == 2) {
      /* 2 = Administrador */
      ui_clear();
      ui_header("LOGIN ADMIN");
      if (!admin_login()) {
        printf("Acceso denegado.\n");
        ui_pause();
        continue;
      }
      menu_admin(&ctx, &cfg);
    } else if (rol == 3) {
      /* 3 = Costurero */
      menu_costurero(&ctx, &cfg);
    } else if (rol == 4) {
      /* 4 = Disenador */
      menu_disenador(&ctx, &cfg);
    } else if (rol == 5) {
      /* 5 = Cliente */
      menu_cliente(&ctx, &cfg);
    } else if (rol == 6) {
      /* 6 = Cargar pedido sin login */
      cargar_pedido_rapido(&ctx, &cfg);
    }
  }

  ui_clear();
  printf("Saliendo...\n");
  return 0;
}

/* =========================
   IMPLEMENTACION
   ========================= */

/* ---------- UI ---------- */
void ui_clear(void) {
#ifdef _WIN32
  system("cls");
#else
  system("clear");
#endif
}
void ui_line(void) { printf("------------------------------------------------------------\n"); }
void ui_header(const char* title) {
  ui_line();
  /* Cyan header */
  printf("\x1b[36m| %-58s |\x1b[0m\n", title ? title : "");
  ui_line();
} 
void ui_pause(void) {
  printf("\nENTER para continuar...");
  char tmp[8];
  fgets(tmp, sizeof(tmp), stdin);
}
bool ui_confirm(const char* prompt) {
  char buf[8];
  if (prompt) { printf("%s ", prompt); fflush(stdout); }
  printf("(s/n): ");
  if (!fgets(buf, sizeof(buf), stdin)) return false;
  return (buf[0] == 's' || buf[0] == 'S');
}

/* ---------- INPUT ---------- */
void strip_newline(char* s) {
  if (!s) return;
  size_t n = strlen(s);
  if (n && s[n-1] == '\n') s[n-1] = '\0';
}
bool read_line(char* out, size_t outSize, const char* prompt) {
  if (!out || outSize == 0) return false;
  if (prompt) printf("%s", prompt);
  if (!fgets(out, (int)outSize, stdin)) return false;
  strip_newline(out);
  /* Entering a single '0' means cancel/volver for interactive prompts */
  if (strcmp(out, "0") == 0) return false;
  return true;
}
bool read_int_range(int* out, const char* prompt, int min, int max) {
  char buf[64];
  while (1) {
    if (!read_line(buf, sizeof(buf), prompt)) return false;
    char* end = NULL;
    errno = 0;
    long v = strtol(buf, &end, 10);
    if (errno != 0 || end == buf || *end != '\0') { printf("Entrada invalida.\n"); continue; }
    if (v == 0) { *out = 0; return true; } /* 0 always means cancel/volver */
    if (v < min || v > max) { printf("Fuera de rango (%d..%d).\n", min, max); continue; }
    *out = (int)v;
    return true;
  }
}
bool read_float_range(float* out, const char* prompt, float min, float max) {
  char buf[64];
  while (1) {
    if (!read_line(buf, sizeof(buf), prompt)) return false;
    char* end = NULL;
    errno = 0;
    float v = strtof(buf, &end);
    if (errno != 0 || end == buf || *end != '\0') { printf("Entrada invalida.\n"); continue; }
    if (v < min || v > max) { printf("Fuera de rango (%.2f..%.2f).\n", min, max); continue; }
    *out = v;
    return true;
  }
}

/* ---------- UTIL ---------- */
void time_to_str(time_t t, char* out, size_t outSize) {
  if (!out || outSize == 0) return;
  if (t == 0) { snprintf(out, outSize, "-"); return; }
  struct tm* tm_info = localtime(&t);
  if (!tm_info) { snprintf(out, outSize, "-"); return; }
  strftime(out, outSize, "%Y-%m-%d %H:%M", tm_info);
}
const char* estado_to_str(EstadoPedido e) {
  switch (e) {
    case EST_EN_ESPERA: return "En espera";
    case EST_EN_PROCESO: return "En proceso";
    case EST_TERMINADO: return "Terminado";
    case EST_ENTREGADO: return "Entregado";
    default: return "Desconocido";
  }
}
void mostrar_tipos_producto(void) {
  printf("\nTipos de producto:\n");
  for (int i = 0; i < (int)(sizeof(TIPOS)/sizeof(TIPOS[0])); i++) {
    printf("  %d) %s\n", (int)TIPOS[i].id, TIPOS[i].nombre);
  }
}

/* contains case-insensitive */
int str_contains_icase(const char* hay, const char* needle) {
  if (!hay || !needle) return 0;
  if (*needle == '\0') return 1;
  for (const char* h = hay; *h; h++) {
    const char* h2 = h;
    const char* n2 = needle;
    while (*h2 && *n2) {
      char ch = *h2, cn = *n2;
      if (ch >= 'A' && ch <= 'Z') ch = (char)(ch - 'A' + 'a');
      if (cn >= 'A' && cn <= 'Z') cn = (char)(cn - 'A' + 'a');
      if (ch != cn) break;
      h2++; n2++;
    }
    if (*n2 == '\0') return 1;
  }
  return 0;
}

/* ---------- TRIMESTRES ---------- */
void quarter_range(int year, int quarter, time_t* outStart, time_t* outEndExclusive) {
  /* quarter: 1..4 */
  int startMonth = 0;
  switch (quarter) {
    case 1: startMonth = 0; break;  /* Jan */
    case 2: startMonth = 3; break;  /* Apr */
    case 3: startMonth = 6; break;  /* Jul */
    case 4: startMonth = 9; break;  /* Oct */
    default: startMonth = 0; break;
  }

  struct tm a; memset(&a, 0, sizeof(a));
  a.tm_year = year - 1900;
  a.tm_mon = startMonth;
  a.tm_mday = 1;
  a.tm_hour = 0; a.tm_min = 0; a.tm_sec = 0;
  time_t start = mktime(&a);

  struct tm b = a;
  b.tm_mon = startMonth + 3; /* end exclusive: +3 months */
  time_t endEx = mktime(&b);

  if (outStart) *outStart = start;
  if (outEndExclusive) *outEndExclusive = endEx;
}

/* ---------- CONFIG ---------- */
Config config_default(void) {
  Config c;
  memset(&c, 0, sizeof(c));
  return c;
}
bool config_save(AppContext* ctx, const Config* cfg) {
  FILE* f = fopen(ctx->path_config, "wb");
  if (!f) return false;
  size_t n = fwrite(cfg, sizeof(Config), 1, f);
  fclose(f);
  return n == 1;
}
bool config_load(AppContext* ctx, Config* cfg) {
  FILE* f = fopen(ctx->path_config, "rb");
  if (!f) {
    *cfg = config_default();
    return config_save(ctx, cfg);
  }
  size_t n = fread(cfg, sizeof(Config), 1, f);
  fclose(f);
  if (n != 1) {
    *cfg = config_default();
    return config_save(ctx, cfg);
  }
  return true;
}

/* ---------- CLIENTES (formato variable con cabecera/version) ---------- */

/* Helpers para serializar */
char* xstrdup(const char* s) {
  if (!s) return NULL;
  size_t n = strlen(s) + 1;
  char* r = malloc(n);
  if (!r) return NULL;
  memcpy(r, s, n);
  return r;
}

bool write_u32(FILE* f, uint32_t v) { return fwrite(&v, sizeof(v), 1, f) == 1; }
bool read_u32(FILE* f, uint32_t* out) { return fread(out, sizeof(*out), 1, f) == 1; }
bool write_u64(FILE* f, uint64_t v) { return fwrite(&v, sizeof(v), 1, f) == 1; }
bool read_u64(FILE* f, uint64_t* out) { return fread(out, sizeof(*out), 1, f) == 1; }

bool write_string(FILE* f, const char* s) {
  uint32_t len = s ? (uint32_t)strlen(s) : 0;
  if (!write_u32(f, len)) return false;
  if (len == 0) return true;
  return fwrite(s, 1, len, f) == len;
}

char* read_string_alloc(FILE* f) {
  uint32_t len = 0;
  if (!read_u32(f, &len)) return NULL;
  char* buf = malloc((size_t)len + 1);
  if (!buf) return NULL;
  if (len > 0) {
    size_t n = fread(buf, 1, len, f);
    if (n != len) { free(buf); return NULL; }
  }
  buf[len] = '\0';
  return buf;
}

/* Cabecera simple: 4 bytes "CLNT" + uint32_t version */
#define CLIENTES_MAGIC "CLNT"
#define CLIENTES_VERSION 1

bool clientes_ensure_header(const char* path) {
  FILE* f = fopen(path, "rb");
  if (!f) {
    /* no existe: crear con cabecera */
    FILE* w = fopen(path, "wb");
    if (!w) return false;
    fwrite(CLIENTES_MAGIC, 1, 4, w);
    uint32_t v = CLIENTES_VERSION; fwrite(&v, sizeof(v), 1, w);
    fclose(w);
    return true;
  }
  fseek(f, 0, SEEK_END);
  long sz = ftell(f);
  fclose(f);
  if (sz == 0) {
    FILE* w = fopen(path, "wb");
    if (!w) return false;
    fwrite(CLIENTES_MAGIC, 1, 4, w);
    uint32_t v = CLIENTES_VERSION; fwrite(&v, sizeof(v), 1, w);
    fclose(w);
  }
  return true;
}

bool cliente_crear(Cliente* c, int idNuevo) {
  if (!c) return false;
  memset(c, 0, sizeof(*c));
  c->idCliente = idNuevo;
  c->fechaAlta = time(NULL);

  char buf[512];
  if (!read_line(buf, sizeof(buf), "Nombre y apellido: ")) return false;
  if (strlen(buf) < 2) { printf("Nombre invalido.\n"); return false; }
  c->nombre = xstrdup(buf);

  if (!read_line(buf, sizeof(buf), "Telefono: ")) return false;
  if (strlen(buf) < 6) { printf("Telefono invalido.\n"); free(c->nombre); c->nombre = NULL; return false; }
  c->telefono = xstrdup(buf);

  if (!read_line(buf, sizeof(buf), "Email (opcional): ")) return false;
  if (strlen(buf) > 0) c->email = xstrdup(buf);
  else c->email = xstrdup("");
  return true;
}

void cliente_free(Cliente* c) {
  if (!c) return;
  if (c->nombre) { free(c->nombre); c->nombre = NULL; }
  if (c->telefono) { free(c->telefono); c->telefono = NULL; }
  if (c->email) { free(c->email); c->email = NULL; }
}

bool clientes_append(const char* path, const Cliente* c) {
  if (!path || !c) return false;
  if (!clientes_ensure_header(path)) return false;
  FILE* f = fopen(path, "ab");
  if (!f) return false;
  uint32_t id = (uint32_t)c->idCliente;
  uint64_t fecha = (uint64_t)c->fechaAlta;
  if (!write_u32(f, id) || !write_u64(f, fecha) || !write_string(f, c->nombre) || !write_string(f, c->telefono) || !write_string(f, c->email)) { fclose(f); return false; }
  fclose(f);
  return true;
}

bool clientes_get_by_id(const char* path, int id, Cliente* out) {
  if (!path) return false;
  FILE* f = fopen(path, "rb");
  if (!f) return false;
  char magic[5] = {0};
  if (fread(magic, 1, 4, f) != 4) { fclose(f); return false; }
  uint32_t ver = 0; if (fread(&ver, sizeof(ver), 1, f) != 1) { fclose(f); return false; }

  while (1) {
    uint32_t idr;
    if (!read_u32(f, &idr)) break;
    uint64_t fecha; if (!read_u64(f, &fecha)) break;
    char* nombre = read_string_alloc(f); if (!nombre) break;
    char* telefono = read_string_alloc(f); if (!telefono) { free(nombre); break; }
    char* email = read_string_alloc(f); if (!email) { free(nombre); free(telefono); break; }

    if ((int)idr == id) {
      if (out) {
        out->idCliente = (int)idr;
        out->fechaAlta = (time_t)fecha;
        out->nombre = nombre;
        out->telefono = telefono;
        out->email = email;
      } else {
        free(nombre); free(telefono); free(email);
      }
      fclose(f);
      return true;
    }

    free(nombre); free(telefono); free(email);
  }

  fclose(f);
  return false;
}

void clientes_buscar_por_nombre(const char* path) {
  ui_clear();
  ui_header("BUSCAR CLIENTE POR NOMBRE/APELLIDO");
  char q[80];
  if (!read_line(q, sizeof(q), "Buscar (texto): ")) return;
  if (strlen(q) < 2) { printf("Minimo 2 caracteres.\n"); ui_pause(); return; }

  FILE* f = fopen(path, "rb");
  if (!f) { printf("No hay clientes.\n"); ui_pause(); return; }

  char magic[5] = {0}; if (fread(magic,1,4,f)!=4) { fclose(f); printf("Archivo clientes corrupto.\n"); ui_pause(); return; }
  uint32_t ver=0; fread(&ver,sizeof(ver),1,f);

  ui_line();
  printf("%-6s %-28s %-16s %-22s\n", "ID", "Nombre", "Telefono", "Email");
  ui_line();

  int found = 0;
  while (1) {
    uint32_t idr; if (!read_u32(f, &idr)) break;
    uint64_t fecha; if (!read_u64(f, &fecha)) break;
    char* nombre = read_string_alloc(f); if (!nombre) break;
    char* telefono = read_string_alloc(f); if (!telefono) { free(nombre); break; }
    char* email = read_string_alloc(f); if (!email) { free(nombre); free(telefono); break; }

    if (str_contains_icase(nombre, q)) {
      printf("%-6d %-28s %-16s %-22s\n", (int)idr, nombre, telefono, email);
      found++;
    }

    free(nombre); free(telefono); free(email);
  }

  fclose(f);
  if (!found) printf("(Sin coincidencias)\n");
  ui_pause();
}

void clientes_buscar_por_telefono(const char* path) {
  ui_clear();
  ui_header("BUSCAR CLIENTE POR TELEFONO");
  char q[40];
  if (!read_line(q, sizeof(q), "Telefono (o parte): ")) return;
  if (strlen(q) < 3) { printf("Minimo 3 caracteres.\n"); ui_pause(); return; }

  FILE* f = fopen(path, "rb");
  if (!f) { printf("No hay clientes.\n"); ui_pause(); return; }

  char magic[5] = {0}; if (fread(magic,1,4,f)!=4) { fclose(f); printf("Archivo clientes corrupto.\n"); ui_pause(); return; }
  uint32_t ver=0; fread(&ver,sizeof(ver),1,f);

  ui_line();
  printf("%-6s %-28s %-16s %-22s\n", "ID", "Nombre", "Telefono", "Email");
  ui_line();

  int found = 0;
  while (1) {
    uint32_t idr; if (!read_u32(f, &idr)) break;
    uint64_t fecha; if (!read_u64(f, &fecha)) break;
    char* nombre = read_string_alloc(f); if (!nombre) break;
    char* telefono = read_string_alloc(f); if (!telefono) { free(nombre); break; }
    char* email = read_string_alloc(f); if (!email) { free(nombre); free(telefono); break; }

    if (str_contains_icase(telefono, q)) {
      printf("%-6d %-28s %-16s %-22s\n", (int)idr, nombre, telefono, email);
      found++;
    }

    free(nombre); free(telefono); free(email);
  }

  fclose(f);
  if (!found) printf("(Sin coincidencias)\n");
  ui_pause();
}

bool cliente_exists_name(const char* path, const char* name) {
  if (!path || !name) return false;
  FILE* f = fopen(path, "rb");
  if (!f) return false;
  char magic[5] = {0}; if (fread(magic,1,4,f)!=4) { fclose(f); return false; }
  uint32_t ver=0; if (fread(&ver,sizeof(ver),1,f)!=1) { fclose(f); return false; }

  while (1) {
    uint32_t idr; if (!read_u32(f, &idr)) break;
    uint64_t fecha; if (!read_u64(f, &fecha)) break;
    char* nombre = read_string_alloc(f); if (!nombre) break;
    char* telefono = read_string_alloc(f); if (!telefono) { free(nombre); break; }
    char* email = read_string_alloc(f); if (!email) { free(nombre); free(telefono); break; }

    if (strcasecmp(nombre, name) == 0) { free(nombre); free(telefono); free(email); fclose(f); return true; }

    free(nombre); free(telefono); free(email);
  }

  fclose(f);
  return false;
} 

/* ---------- TELAS ---------- */
bool tela_crear(Tela* t, int idNuevo) {
  if (!t) return false;
  memset(t, 0, sizeof(*t));
  t->idTela = idNuevo;
  t->fechaAlta = time(NULL);
  t->activo = 1;

  if (!read_line(t->nombre, sizeof(t->nombre), "Nombre tela (ej: Gabardina): ")) return false;
  if (strlen(t->nombre) < 2) return false;
  if (!read_line(t->color, sizeof(t->color), "Color: ")) return false;
  if (strlen(t->color) < 1) return false;

  return true;
}
bool telas_append(const Tela* t) {
  FILE* f = fopen(PATH_TELAS, "ab");
  if (!f) return false;
  size_t n = fwrite(t, sizeof(*t), 1, f);
  fclose(f);
  return n == 1;
}
bool telas_get_by_id(int idTela, Tela* out, long* outPosBytes) {
  FILE* f = fopen(PATH_TELAS, "rb");
  if (!f) return false;
  Tela tmp; long pos = 0;
  while (fread(&tmp, sizeof(tmp), 1, f) == 1) {
    if (tmp.idTela == idTela) {
      if (out) *out = tmp;
      if (outPosBytes) *outPosBytes = pos;
      fclose(f); return true;
    }
    pos += (long)sizeof(Tela);
  }
  fclose(f);
  return false;
}
bool telas_update_inplace(long posBytes, const Tela* t) {
  FILE* f = fopen(PATH_TELAS, "rb+");
  if (!f) return false;
  if (fseek(f, posBytes, SEEK_SET) != 0) { fclose(f); return false; }
  size_t n = fwrite(t, sizeof(*t), 1, f);
  fclose(f);
  return n == 1;
}

/* stock total = suma de metrosRestantes de lotes de esa tela */
float tela_stock_total(int idTela) {
  FILE* f = fopen(PATH_TELA_LOTES, "rb");
  if (!f) return 0.0f;
  TelaLote l;
  double sum = 0.0;
  while (fread(&l, sizeof(l), 1, f) == 1) {
    if (l.idTela == idTela && l.metrosRestantes > 0.0001f) sum += l.metrosRestantes;
  }
  fclose(f);
  return (float)sum;
}

void telas_listar(void) {
  FILE* f = fopen(PATH_TELAS, "rb");
  if (!f) { printf("No hay telas.\n"); return; }

  ui_line();
  printf("%-6s %-18s %-14s %-10s %-8s\n", "ID", "Nombre", "Color", "Stock(m)", "Activo");
  ui_line();

  Tela t;
  int count = 0;
  while (fread(&t, sizeof(t), 1, f) == 1) {
    float st = tela_stock_total(t.idTela);
    printf("%-6d %-18s %-14s %-10.2f %-8s\n",
      (int)t.idTela, t.nombre, t.color, st, t.activo ? "SI" : "NO");
    count++;
  }
  fclose(f);
  if (count == 0) printf("(Sin registros)\n");
}

/* ---------- LOTES DE TELA (COMPRAS) ---------- */
bool lote_crear(TelaLote* l, int idNuevo, int idTela) {
  if (!l) return false;
  memset(l, 0, sizeof(*l));
  l->idLote = idNuevo;
  l->idTela = idTela;
  l->fechaCompra = time(NULL);

  if (!read_float_range(&l->metrosComprados, "Metros comprados (lote): ", 0.01f, 1000000.0f)) return false;
  l->metrosRestantes = l->metrosComprados;
  if (!read_float_range(&l->costoTotal, "Costo TOTAL del lote ($): ", 0.0f, 100000000.0f)) return false;
  return true;
}
bool lotes_append(const TelaLote* l) {
  FILE* f = fopen(PATH_TELA_LOTES, "ab");
  if (!f) return false;
  size_t n = fwrite(l, sizeof(*l), 1, f);
  fclose(f);
  return n == 1;
}
void lotes_listar_por_tela(int idTela) {
  FILE* f = fopen(PATH_TELA_LOTES, "rb");
  if (!f) { printf("No hay lotes.\n"); return; }

  ui_line();
  printf("%-6s %-12s %-12s %-12s\n", "Lote", "Comprado", "Restante", "CostoTot");
  ui_line();

  TelaLote l;
  int count = 0;
  while (fread(&l, sizeof(l), 1, f) == 1) {
    if (l.idTela != idTela) continue;
    printf("%-6d %-12.2f %-12.2f %-12.2f\n", (int)l.idLote, l.metrosComprados, l.metrosRestantes, l.costoTotal);
    count++;
  }
  fclose(f);
  if (count == 0) printf("(Sin lotes para esa tela)\n");
}

/* Consume metros por FIFO (lotes más viejos primero).
   Devuelve costo real según costo/metro de cada lote consumido.
   Implementación: lee todo, modifica, reescribe archivo completo (simple y seguro). */
bool consumir_tela_fifo(int idTela, float metros, float* outCostoReal) {
  if (metros <= 0.0f) return false;

  FILE* f = fopen(PATH_TELA_LOTES, "rb");
  if (!f) return false;

  /* Cargar lotes en memoria */
  size_t cap = 128, n = 0;
  TelaLote* arr = (TelaLote*)malloc(sizeof(TelaLote) * cap);
  if (!arr) { fclose(f); return false; }

  TelaLote tmp;
  while (fread(&tmp, sizeof(tmp), 1, f) == 1) {
    if (n == cap) {
      cap *= 2;
      TelaLote* arr2 = (TelaLote*)realloc(arr, sizeof(TelaLote) * cap);
      if (!arr2) { free(arr); fclose(f); return false; }
      arr = arr2;
    }
    arr[n++] = tmp;
  }
  fclose(f);

  /* Calcular stock disponible de esa tela */
  double stock = 0.0;
  for (size_t i = 0; i < n; i++) {
    if (arr[i].idTela == idTela && arr[i].metrosRestantes > 0.0001f) stock += arr[i].metrosRestantes;
  }
  if (stock + 0.0001 < metros) {
    free(arr);
    return false; /* no alcanza */
  }

  double costo = 0.0;
  double need = metros;

  /* FIFO: asumimos que el archivo está en orden de carga (append). */
  for (size_t i = 0; i < n && need > 0.000001; i++) {
    if (arr[i].idTela != idTela) continue;
    if (arr[i].metrosRestantes <= 0.0001f) continue;

    double take = arr[i].metrosRestantes;
    if (take > need) take = need;

    /* costo por metro del lote */
    double cpm = 0.0;
    if (arr[i].metrosComprados > 0.000001f) cpm = (double)arr[i].costoTotal / (double)arr[i].metrosComprados;

    costo += take * cpm;
    arr[i].metrosRestantes -= (float)take;
    need -= take;
  }

  /* Reescribir archivo completo */
  FILE* w = fopen(PATH_TELA_LOTES, "wb");
  if (!w) { free(arr); return false; }
  size_t wr = fwrite(arr, sizeof(TelaLote), n, w);
  fclose(w);
  free(arr);

  if (wr != n) return false;
  if (outCostoReal) *outCostoReal = (float)costo;
  return true;
}

/* ---------- COSTUREROS ---------- */
bool costurero_crear(Costurero* c, int idNuevo) {
  if (!c) return false;
  memset(c, 0, sizeof(*c));
  c->idCosturero = idNuevo;
  c->fechaAlta = time(NULL);
  c->activo = 1;

  if (!read_line(c->nombre, sizeof(c->nombre), "Nombre costurero: ")) return false;
  if (!read_line(c->telefono, sizeof(c->telefono), "Telefono: ")) return false;
  if (!read_float_range(&c->pagoPorTrabajo, "Pago por trabajo terminado ($): ", 0.0f, 100000000.0f)) return false;

  c->trabajosTerminados = 0;
  return true;
}
bool costureros_append(const Costurero* c) {
  FILE* f = fopen(PATH_COSTUREROS, "ab");
  if (!f) return false;
  size_t n = fwrite(c, sizeof(*c), 1, f);
  fclose(f);
  return n == 1;
}
void costureros_listar(void) {
  FILE* f = fopen(PATH_COSTUREROS, "rb");
  if (!f) { printf("No hay costureros.\n"); return; }
  ui_line();
  printf("%-6s %-22s %-14s %-10s %-10s %-8s\n", "ID", "Nombre", "Telefono", "Pago/tr", "Trabajos", "Activo");
  ui_line();
  Costurero c; int count=0;
  while (fread(&c, sizeof(c), 1, f) == 1) {
    printf("%-6d %-22s %-14s %-10.2f %-10d %-8s\n",
      (int)c.idCosturero, c.nombre, c.telefono, c.pagoPorTrabajo, (int)c.trabajosTerminados, c.activo?"SI":"NO");
    count++;
  }
  fclose(f);
  if (!count) printf("(Sin registros)\n");
}

void costureros_buscar_por_nombre(void) {
  ui_clear(); ui_header("BUSCAR COSTURERO POR NOMBRE");
  char q[64];
  if (!read_line(q, sizeof(q), "Buscar (texto): ")) return;
  if (strlen(q) < 3) { printf("Minimo 3 caracteres.\n"); ui_pause(); return; }

  FILE* f = fopen(PATH_COSTUREROS, "rb");
  if (!f) { printf("No hay costureros.\n"); ui_pause(); return; }

  ui_line();
  printf("%-6s %-22s %-14s %-10s %-10s %-8s\n", "ID", "Nombre", "Telefono", "Pago/tr", "Trabajos", "Activo");
  ui_line();

  Costurero c; int found = 0;
  while (fread(&c, sizeof(c), 1, f) == 1) {
    if (str_contains_icase(c.nombre, q)) {
      printf("%-6d %-22s %-14s %-10.2f %-10d %-8s\n",
        (int)c.idCosturero, c.nombre, c.telefono, c.pagoPorTrabajo, (int)c.trabajosTerminados, c.activo?"SI":"NO");
      found++;
    }
  }

  fclose(f);
  if (!found) printf("(Sin coincidencias)\n");
  ui_pause();
}

void disenadores_buscar_por_nombre(void) {
  ui_clear(); ui_header("BUSCAR DISENADOR POR NOMBRE");
  char q[64];
  if (!read_line(q, sizeof(q), "Buscar (texto): ")) return;
  if (strlen(q) < 3) { printf("Minimo 3 caracteres.\n"); ui_pause(); return; }

  FILE* f = fopen(PATH_DISENADORES, "rb");
  if (!f) { printf("No hay disenadores.\n"); ui_pause(); return; }

  ui_line();
  printf("%-6s %-26s %-14s %-8s\n", "ID", "Nombre", "Telefono", "Activo");
  ui_line();

  Disenador d; int found = 0;
  while (fread(&d, sizeof(d), 1, f) == 1) {
    if (str_contains_icase(d.nombre, q)) {
      printf("%-6d %-26s %-14s %-8s\n", (int)d.idDisenador, d.nombre, d.telefono, d.activo?"SI":"NO");
      found++;
    }
  }

  fclose(f);
  if (!found) printf("(Sin coincidencias)\n");
  ui_pause();
}
bool costureros_get_by_id(int id, Costurero* out, long* outPosBytes) {
  FILE* f = fopen(PATH_COSTUREROS, "rb");
  if (!f) return false;
  Costurero tmp; long pos=0;
  while (fread(&tmp, sizeof(tmp), 1, f) == 1) {
    if (tmp.idCosturero == id) {
      if (out) *out = tmp;
      if (outPosBytes) *outPosBytes = pos;
      fclose(f); return true;
    }
    pos += (long)sizeof(Costurero);
  }
  fclose(f);
  return false;
}
bool costureros_update_inplace(long posBytes, const Costurero* c) {
  FILE* f = fopen(PATH_COSTUREROS, "rb+");
  if (!f) return false;
  if (fseek(f, posBytes, SEEK_SET) != 0) { fclose(f); return false; }
  size_t n = fwrite(c, sizeof(*c), 1, f);
  fclose(f);
  return n == 1;
}

/* ---------- DISENADORES ---------- */
bool disenador_crear(Disenador* d, int idNuevo) {
  if (!d) return false;
  memset(d, 0, sizeof(*d));
  d->idDisenador = idNuevo;
  d->fechaAlta = time(NULL);
  d->activo = 1;

  if (!read_line(d->nombre, sizeof(d->nombre), "Nombre disenador: ")) return false;
  if (!read_line(d->telefono, sizeof(d->telefono), "Telefono: ")) return false;
  return true;
}
bool disenadores_append(const Disenador* d) {
  FILE* f = fopen(PATH_DISENADORES, "ab");
  if (!f) return false;
  size_t n = fwrite(d, sizeof(*d), 1, f);
  fclose(f);
  return n == 1;
}
void disenadores_listar(void) {
  FILE* f = fopen(PATH_DISENADORES, "rb");
  if (!f) { printf("No hay disenadores.\n"); return; }
  ui_line();
  printf("%-6s %-26s %-14s %-8s\n", "ID", "Nombre", "Telefono", "Activo");
  ui_line();
  Disenador d; int count=0;
  while (fread(&d, sizeof(d), 1, f) == 1) {
    printf("%-6d %-26s %-14s %-8s\n", (int)d.idDisenador, d.nombre, d.telefono, d.activo?"SI":"NO");
    count++;
  }
  fclose(f);
  if (!count) printf("(Sin registros)\n");
}
bool disenadores_get_by_id(int id, Disenador* out, long* outPosBytes) {
  FILE* f = fopen(PATH_DISENADORES, "rb");
  if (!f) return false;
  Disenador tmp; long pos=0;
  while (fread(&tmp, sizeof(tmp), 1, f) == 1) {
    if (tmp.idDisenador == id) {
      if (out) *out = tmp;
      if (outPosBytes) *outPosBytes = pos;
      fclose(f); return true;
    }
    pos += (long)sizeof(Disenador);
  }
  fclose(f);
  return false;
}

/* ---------- GASTOS ---------- */
bool gasto_crear(Gasto* g, int idNuevo) {
  if (!g) return false;
  memset(g, 0, sizeof(*g));
  g->idGasto = idNuevo;
  g->fecha = time(NULL);

  if (!read_line(g->categoria, sizeof(g->categoria), "Categoria (hilo/elastico/bolsas/traslados/etc): ")) return false;
  if (strlen(g->categoria) < 2) return false;

  if (!read_line(g->descripcion, sizeof(g->descripcion), "Descripcion (opcional): ")) return false;
  if (!read_float_range(&g->monto, "Monto ($): ", 0.0f, 100000000.0f)) return false;
  return true;
}
bool gastos_append(const Gasto* g) {
  FILE* f = fopen(PATH_GASTOS, "ab");
  if (!f) return false;
  size_t n = fwrite(g, sizeof(*g), 1, f);
  fclose(f);
  return n == 1;
}
void gastos_listar(void) {
  FILE* f = fopen(PATH_GASTOS, "rb");
  if (!f) { printf("No hay gastos.\n"); return; }
  ui_line();
  printf("%-6s %-12s %-14s %-10s %-30s\n", "ID", "Fecha", "Categoria", "Monto", "Desc");
  ui_line();
  Gasto g; int count=0;
  while (fread(&g, sizeof(g), 1, f) == 1) {
    char fecha[32]; time_to_str(g.fecha, fecha, sizeof(fecha));
    char f10[11]={0}; strncpy(f10, fecha, 10);
    printf("%-6d %-12s %-14s %-10.2f %-30s\n",
      (int)g.idGasto, f10, g.categoria, g.monto, g.descripcion);
    count++;
  }
  fclose(f);
  if (!count) printf("(Sin registros)\n");
}
float gastos_sumar_en_rango(time_t start, time_t endExclusive) {
  FILE* f = fopen(PATH_GASTOS, "rb");
  if (!f) return 0.0f;
  Gasto g; double sum=0.0;
  while (fread(&g, sizeof(g), 1, f) == 1) {
    if (g.fecha >= start && g.fecha < endExclusive) sum += g.monto;
  }
  fclose(f);
  return (float)sum;
}

/* ---------- PAGOS COSTURA ---------- */
bool pago_costura_append(const PagoCostura* p) {
  FILE* f = fopen(PATH_PAGOS_COSTURA, "ab");
  if (!f) return false;
  size_t n = fwrite(p, sizeof(*p), 1, f);
  fclose(f);
  return n == 1;
}
float pagos_costura_sumar_en_rango(time_t start, time_t endExclusive) {
  FILE* f = fopen(PATH_PAGOS_COSTURA, "rb");
  if (!f) return 0.0f;
  PagoCostura p; double sum=0.0;
  while (fread(&p, sizeof(p), 1, f) == 1) {
    if (p.fecha >= start && p.fecha < endExclusive) sum += p.monto;
  }
  fclose(f);
  return (float)sum;
}
void pagos_costura_listar_por_costurero(int idCosturero) {
  FILE* f = fopen(PATH_PAGOS_COSTURA, "rb");
  if (!f) { printf("No hay pagos.\n"); return; }
  ui_line();
  printf("%-6s %-12s %-10s %-10s\n", "ID", "Fecha", "Pedido", "Monto");
  ui_line();
  PagoCostura p; int count=0;
  while (fread(&p, sizeof(p), 1, f) == 1) {
    if (p.idCosturero != idCosturero) continue;
    char fecha[32]; time_to_str(p.fecha, fecha, sizeof(fecha));
    char f10[11]={0}; strncpy(f10, fecha, 10);
    printf("%-6d %-12s %-10d %-10.2f\n", (int)p.idPago, f10, (int)p.idPedido, p.monto);
    count++;
  }
  fclose(f);
  if (!count) printf("(Sin pagos)\n");
}

/* ---------- PEDIDOS ---------- */
bool pedido_crear(Pedido* p, int idNuevo, int idCliente) {
  if (!p) return false;
  memset(p, 0, sizeof(*p));
  p->idPedido = idNuevo;
  p->idCliente = idCliente;
  p->estado = EST_EN_ESPERA;
  p->fechaCreacion = time(NULL);
  p->fechaUltimoCambio = p->fechaCreacion;

  mostrar_tipos_producto();
  int tipo=0;
  if (!read_int_range(&tipo, "Tipo (1..5): ", 1, 5)) return false;
  p->idTipoProducto = tipo;

  if (!read_float_range(&p->anchoCm, "Ancho (cm): ", 1.0f, 2000.0f)) return false;
  if (!read_float_range(&p->altoCm, "Alto (cm): ", 1.0f, 2000.0f)) return false;
  if (!read_float_range(&p->profundoCm, "Profundo (cm, 0 si no aplica): ", 0.0f, 2000.0f)) return false;

  if (!read_line(p->observaciones, sizeof(p->observaciones), "Observaciones (opcional): ")) return false;

  p->idDisenadorAsignado = 0;
  p->rutaImagenDiseno[0] = '\0';
  p->idCostureroAsignado = 0;

  p->idTelaUsada = 0;
  p->metrosTelaUsados = 0.0f;
  p->costoTelaReal = 0.0f;

  if (!read_float_range(&p->precioCobrado, "Precio total ($): ", 0.0f, 100000000.0f)) return false;
  if (!read_float_range(&p->pagado, "Pagado hasta ahora ($): ", 0.0f, p->precioCobrado)) return false;

  return true;
}
bool pedidos_append(const Pedido* p) {
  FILE* f = fopen(PATH_PEDIDOS, "ab");
  if (!f) return false;
  size_t n = fwrite(p, sizeof(*p), 1, f);
  fclose(f);
  return n == 1;
}
bool pedidos_get_by_id(int idPedido, Pedido* out, long* outPosBytes) {
  FILE* f = fopen(PATH_PEDIDOS, "rb");
  if (!f) return false;
  Pedido tmp; long pos=0;
  while (fread(&tmp, sizeof(tmp), 1, f) == 1) {
    if (tmp.idPedido == idPedido) {
      if (out) *out = tmp;
      if (outPosBytes) *outPosBytes = pos;
      fclose(f); return true;
    }
    pos += (long)sizeof(Pedido);
  }
  fclose(f);
  return false;
}
bool pedidos_update_inplace(long posBytes, const Pedido* p) {
  FILE* f = fopen(PATH_PEDIDOS, "rb+");
  if (!f) return false;
  if (fseek(f, posBytes, SEEK_SET) != 0) { fclose(f); return false; }
  size_t n = fwrite(p, sizeof(*p), 1, f);
  fclose(f);
  return n == 1;
}
void pedidos_listar_por_estado(EstadoPedido est) {
  FILE* f = fopen(PATH_PEDIDOS, "rb");
  if (!f) { printf("No hay pedidos.\n"); return; }
  ui_line();
  printf("%-6s %-8s %-12s %-10s %-10s\n", "ID", "Cliente", "Estado", "Costurero", "Disenador");
  ui_line();
  Pedido p; int count=0;
  while (fread(&p, sizeof(p), 1, f) == 1) {
    if (p.estado != est) continue;
    printf("%-6d %-8d %-12s %-10d %-10d\n",
      (int)p.idPedido, (int)p.idCliente, estado_to_str(p.estado),
      (int)p.idCostureroAsignado, (int)p.idDisenadorAsignado);
    count++;
  }
  fclose(f);
  if (!count) printf("(Sin pedidos en este estado)\n");
}
void pedidos_listar_resumen(void) {
  FILE* f = fopen(PATH_PEDIDOS, "rb");
  if (!f) { printf("No hay pedidos.\n"); return; }
  ui_line();
  printf("%-6s %-8s %-12s %-10s %-10s %-10s\n", "ID", "Cliente", "Estado", "Costurero", "Tela", "mTela");
  ui_line();
  Pedido p; int count=0;
  while (fread(&p, sizeof(p), 1, f) == 1) {
    printf("%-6d %-8d %-12s %-10d %-10d %-10.2f\n",
      (int)p.idPedido, (int)p.idCliente, estado_to_str(p.estado),
      (int)p.idCostureroAsignado, (int)p.idTelaUsada, p.metrosTelaUsados);
    count++;
  }
  fclose(f);
  if (!count) printf("(Sin registros)\n");
}

/* ---------- LOGIN ADMIN ---------- */
int admin_login(void) {
  char user[64], pass[64];
  if (!read_line(user, sizeof(user), "Usuario: ")) return 0;
  if (!read_line(pass, sizeof(pass), "Contrasena: ")) return 0;
  return (strcmp(user, ADMIN_USER) == 0 && strcmp(pass, ADMIN_PASS) == 0);
}

/* =========================
   MENUS
   ========================= */
void menu_admin(AppContext* ctx, Config* cfg) {
  while (1) {
    ui_clear();
    ui_header("ADMIN");
    printf("1) Alta cliente\n");
    printf("2) Alta pedido\n");
    printf("3) Busquedas de clientes\n");
    printf("4) Telas + Compras (lotes)\n");
    printf("5) Personal (costureros/disenadores)\n");
    printf("6) Gastos generales (hilo/elastico/bolsas/traslados)\n");
    printf("7) Reportes (TRIMESTRALES)\n");
    printf("8) Listar pedidos (resumen)\n");
    printf("0) Volver\n");
    ui_line();

    int op=0;
    if (!read_int_range(&op, "Opcion: ", 0, 8)) return;
    if (op==0) return;

    if (op==1) admin_alta_cliente(ctx, cfg);
    if (op==2) admin_alta_pedido(ctx, cfg);
    if (op==3) admin_busquedas_clientes(ctx);
    if (op==4) admin_telas_y_compras(ctx, cfg);
    if (op==5) admin_personal(ctx, cfg);
    if (op==6) admin_gastos(ctx, cfg);
    if (op==7) admin_reportes(ctx, cfg);
    if (op==8) { ui_clear(); ui_header("PEDIDOS - RESUMEN"); pedidos_listar_resumen(); ui_pause(); }
  }
} 



void menu_costurero(AppContext* ctx, Config* cfg) {
  ui_clear(); ui_header("LOGIN COSTURERO");
  costureros_listar(); ui_line();
  int idc=0; if (!read_int_range(&idc, "ID costurero: ", 1, 100000000)) return;

  Costurero c; long posC=0;
  if (!costureros_get_by_id((int)idc, &c, &posC) || !c.activo) {
    printf("Costurero inexistente o inactivo.\n"); ui_pause(); return;
  }

  while (1) {
    ui_clear(); char title[120]; snprintf(title, sizeof(title), "COSTURERO - %s (ID %d)", c.nombre, (int)c.idCosturero);
    ui_header(title);

    printf("1) Ver pedidos en espera\n");
    printf("2) Tomar pedido (En proceso)\n");
    printf("3) Ver mis pedidos\n");
    printf("4) Terminar pedido (descuenta tela FIFO + pago)\n");
    printf("5) Ver mis pagos\n");
    printf("0) Volver\n"); ui_line();

    int op=0; if (!read_int_range(&op, "Opcion: ", 0, 5)) return; if (op==0) return;

    if (op==1) { ui_clear(); ui_header("PEDIDOS EN ESPERA"); pedidos_listar_por_estado(EST_EN_ESPERA); ui_pause(); }
    if (op==2) { costurero_tomar_pedido(ctx, cfg, c.idCosturero); costureros_get_by_id(c.idCosturero, &c, &posC); }
    if (op==3) { ui_clear(); ui_header("MIS PEDIDOS"); costurero_ver_mis_pedidos(ctx, c.idCosturero); ui_pause(); }
    if (op==4) { costurero_terminar_pedido(ctx, cfg, c.idCosturero); costureros_get_by_id(c.idCosturero, &c, &posC); }
    if (op==5) { ui_clear(); ui_header("MIS PAGOS"); pagos_costura_listar_por_costurero(c.idCosturero); ui_pause(); }
  }
}


void menu_disenador(AppContext* ctx, Config* cfg) {
  ui_clear();
  ui_header("LOGIN DISENADOR");
  disenadores_listar();
  ui_line();
  int idd=0;
  if (!read_int_range(&idd, "ID disenador: ", 1, 100000000)) return;

  Disenador d; long posD=0;
  if (!disenadores_get_by_id((int)idd, &d, &posD) || !d.activo) {
    printf("Disenador inexistente o inactivo.\n");
    ui_pause();
    return;
  }

  while (1) {
    ui_clear();
    char title[120];
    snprintf(title, sizeof(title), "DISENADOR - %s (ID %d)", d.nombre, (int)d.idDisenador);
    ui_header(title);

    printf("1) Ver pedidos en espera\n");
    printf("2) Adjuntar/actualizar imagen a pedido\n");
    printf("0) Volver\n");
    ui_line();

    int op=0;
    if (!read_int_range(&op, "Opcion: ", 0, 2)) return;
    if (op==0) return;

    if (op==1) { ui_clear(); ui_header("PEDIDOS EN ESPERA"); pedidos_listar_por_estado(EST_EN_ESPERA); ui_pause(); }
    if (op==2) disenador_adjuntar_imagen(cfg, d.idDisenador);
  }
}

void menu_cliente(AppContext* ctx, Config* cfg) {
  (void)cfg;
  while (1) {
    ui_clear();
    ui_header("CLIENTE");
    printf("1) Consultar pedidos y deuda (por ID cliente)\n");
    printf("0) Volver\n");
    ui_line();
    int op=0;
    if (!read_int_range(&op, "Opcion: ", 0, 1)) return;
    if (op==0) return;
    if (op==1) cliente_consultar(ctx->path_clientes);
  }
}

/* =========================
   ADMIN - FLOWS
   ========================= */

void admin_alta_cliente(AppContext* ctx, Config* cfg) {
  ui_clear();
  ui_header("ADMIN - ALTA CLIENTE");
  cfg->ultimoIdCliente++;
  Cliente c;
  if (!cliente_crear(&c, cfg->ultimoIdCliente)) {
    printf("Error creando cliente.\n");
    cfg->ultimoIdCliente--;
    ui_pause();
    return;
  }
  /* Check duplicate by name */
  extern bool cliente_exists_name(const char* path, const char* name);
  if (cliente_exists_name(ctx->path_clientes, c.nombre)) {
    if (!ui_confirm("Ya existe un cliente con este nombre. Crear de todos modos?")) {
      cliente_free(&c);
      cfg->ultimoIdCliente--;
      printf("Operacion cancelada.\n"); ui_pause(); return;
    }
  }

  if (!clientes_append(ctx->path_clientes, &c)) {
    printf("Error guardando cliente.\n");
    cliente_free(&c);
    cfg->ultimoIdCliente--;
    ui_pause();
    return;
  }
  config_save(ctx, cfg);
  printf("Cliente creado. ID=%d\n", (int)c.idCliente);
  cliente_free(&c);
  ui_pause();
} 

void admin_alta_pedido(AppContext* ctx, Config* cfg) {
  ui_clear();
  ui_header("ADMIN - ALTA PEDIDO");
  int idc=0;
  Cliente c; memset(&c,0,sizeof(c));

  /* Loop until a client is confirmed or user cancels */
  while (1) {
    if (!read_int_range(&idc, "ID cliente (0 para cancelar): ", 0, 100000000)) return;
    if (idc == 0) return;

    if (clientes_get_by_id(ctx->path_clientes, (int)idc, &c)) {
      printf("Cliente: ID=%d Nombre=%s Tel=%s\n", (int)c.idCliente, c.nombre, c.telefono);
      if (ui_confirm("Confirmar cliente?")) break; /* proceed with this client */
      cliente_free(&c); /* free allocated strings and allow re-enter */
      continue;
    }

    /* Cliente no existe: ofrecer buscar o crear */
    printf("Cliente no existe.\n");
    ui_line();
    printf("1) Buscar por nombre\n");
    printf("2) Crear nuevo cliente\n");
    printf("0) Cancelar\n");
    ui_line();
    int o=0; if (!read_int_range(&o, "Opcion: ", 0, 2)) { return; }
    if (o==0) return;
    if (o==1) { clientes_buscar_por_nombre(ctx->path_clientes); continue; }
    if (o==2) { admin_alta_cliente(ctx, cfg); continue; }
  }

  cfg->ultimoIdPedido++;
  Pedido p;
  if (!pedido_crear(&p, cfg->ultimoIdPedido, (int)idc)) {
    printf("Error creando pedido.\n");
    cfg->ultimoIdPedido--;
    cliente_free(&c);
    ui_pause();
    return;
  }

  if (!pedidos_append(&p)) {
    printf("Error guardando pedido.\n");
    cfg->ultimoIdPedido--;
    ui_pause();
    return;
  }

  config_save(ctx, cfg);
  printf("Pedido creado ID=%d.\n", (int)p.idPedido);
  ui_pause();
}

void admin_busquedas_clientes(AppContext* ctx) {
  while (1) {
    ui_clear();
    ui_header("BUSQUEDAS CLIENTES");
    printf("1) Buscar por nombre/apellido\n");
    printf("2) Buscar por telefono\n");
    printf("0) Volver\n");
    ui_line();
    int op=0;
    if (!read_int_range(&op, "Opcion: ", 0, 2)) return;
    if (op==0) return;
    if (op==1) clientes_buscar_por_nombre(ctx->path_clientes);
    if (op==2) clientes_buscar_por_telefono(ctx->path_clientes);
  }
}

void admin_telas_y_compras(AppContext* ctx, Config* cfg) {
  while (1) {
    ui_clear();
    ui_header("TELAS + COMPRAS (LOTES)");
    printf("1) Alta tela\n");
    printf("2) Listar telas + stock\n");
    printf("3) Comprar tela (crear lote)\n");
    printf("4) Ver lotes de una tela\n");
    printf("0) Volver\n");
    ui_line();

    int op=0;
    if (!read_int_range(&op, "Opcion: ", 0, 4)) return;
    if (op==0) return;

    if (op==1) {
      ui_clear(); ui_header("ALTA TELA");
      cfg->ultimoIdTela++;
      Tela t;
      if (!tela_crear(&t, cfg->ultimoIdTela)) {
        printf("Error creando tela.\n");
        cfg->ultimoIdTela--;
        ui_pause(); continue;
      }
      if (!telas_append(&t)) {
        printf("Error guardando tela.\n");
        cfg->ultimoIdTela--;
        ui_pause(); continue;
      }
      config_save(ctx, cfg);
      printf("Tela creada ID=%d\n", (int)t.idTela);
      ui_pause();
    }

    if (op==2) {
      ui_clear(); ui_header("TELAS + STOCK");
      telas_listar();
      ui_pause();
    }

    if (op==3) {
      ui_clear(); ui_header("COMPRAR TELA (LOTE)");
      telas_listar();
      ui_line();
      int idt=0;
      if (!read_int_range(&idt, "ID tela: ", 1, 100000000)) { ui_pause(); continue; }
      Tela t; long posT=0;
      if (!telas_get_by_id((int)idt, &t, &posT) || !t.activo) {
        printf("Tela inexistente o inactiva.\n");
        ui_pause(); continue;
      }

      cfg->ultimoIdTelaLote++;
      TelaLote l;
      if (!lote_crear(&l, cfg->ultimoIdTelaLote, (int)idt)) {
        printf("Error creando lote.\n");
        cfg->ultimoIdTelaLote--;
        ui_pause(); continue;
      }
      if (!lotes_append(&l)) {
        printf("Error guardando lote.\n");
        cfg->ultimoIdTelaLote--;
        ui_pause(); continue;
      }
      config_save(ctx, cfg);
      printf("Lote creado ID=%d para tela %d.\n", (int)l.idLote, (int)idt);
      ui_pause();
    }

    if (op==4) {
      ui_clear(); ui_header("VER LOTES POR TELA");
      telas_listar();
      ui_line();
      int idt=0;
      if (!read_int_range(&idt, "ID tela: ", 1, 100000000)) { ui_pause(); continue; }
      printf("\nLotes de la tela %d:\n", idt);
      lotes_listar_por_tela((int)idt);
      ui_pause();
    }
  }
}

void admin_personal(AppContext* ctx, Config* cfg) {
  while (1) {
    ui_clear();
    ui_header("ADMIN - PERSONAL");
    printf("1) Alta costurero\n");
    printf("2) Listar costureros\n");
    printf("3) Alta disenador\n");
    printf("4) Listar disenadores\n");
    printf("0) Volver\n");
    ui_line();
    int op=0;
    if (!read_int_range(&op, "Opcion: ", 0, 4)) return;
    if (op==0) return;

    if (op==1) {
      ui_clear(); ui_header("ALTA COSTURERO");
      cfg->ultimoIdCosturero++;
      Costurero c;
      if (!costurero_crear(&c, cfg->ultimoIdCosturero)) {
        printf("Error creando costurero.\n");
        cfg->ultimoIdCosturero--;
        ui_pause(); continue;
      }
      if (!costureros_append(&c)) {
        printf("Error guardando costurero.\n");
        cfg->ultimoIdCosturero--;
        ui_pause(); continue;
      }
      config_save(ctx, cfg);
      printf("Costurero creado ID=%d\n", (int)c.idCosturero);
      ui_pause();
    }

    if (op==2) {
      ui_clear(); ui_header("LISTA COSTUREROS");
      costureros_listar();
      ui_pause();
    }

    if (op==3) {
      ui_clear(); ui_header("ALTA DISENADOR");
      cfg->ultimoIdDisenador++;
      Disenador d;
      if (!disenador_crear(&d, cfg->ultimoIdDisenador)) {
        printf("Error creando disenador.\n");
        cfg->ultimoIdDisenador--;
        ui_pause(); continue;
      }
      if (!disenadores_append(&d)) {
        printf("Error guardando disenador.\n");
        cfg->ultimoIdDisenador--;
        ui_pause(); continue;
      }
      config_save(ctx, cfg);
      printf("Disenador creado ID=%d\n", (int)d.idDisenador);
      ui_pause();
    }

    if (op==4) {
      ui_clear(); ui_header("LISTA DISENADORES");
      disenadores_listar();
      ui_pause();
    }
  }
}

void admin_gastos(AppContext* ctx, Config* cfg) {
  while (1) {
    ui_clear();
    ui_header("ADMIN - GASTOS GENERALES");
    printf("1) Cargar gasto\n");
    printf("2) Listar gastos\n");
    printf("0) Volver\n");
    ui_line();
    int op=0;
    if (!read_int_range(&op, "Opcion: ", 0, 2)) return;
    if (op==0) return;

    if (op==1) {
      ui_clear(); ui_header("CARGAR GASTO");
      cfg->ultimoIdGasto++;
      Gasto g;
      if (!gasto_crear(&g, cfg->ultimoIdGasto)) {
        printf("Error creando gasto.\n");
        cfg->ultimoIdGasto--;
        ui_pause(); continue;
      }
      if (!gastos_append(&g)) {
        printf("Error guardando gasto.\n");
        cfg->ultimoIdGasto--;
        ui_pause(); continue;
      }
      config_save(ctx, cfg);
      printf("Gasto registrado ID=%d\n", (int)g.idGasto);
      ui_pause();
    }

    if (op==2) {
      ui_clear(); ui_header("LISTA GASTOS");
      gastos_listar();
      ui_pause();
    }
  }
}

void admin_reportes(AppContext* ctx, Config* cfg) {
  while (1) {
    ui_clear();
    ui_header("REPORTES TRIMESTRALES");
    printf("1) Ver reporte trimestral (pantalla)\n");
    printf("2) Exportar reporte trimestral a CSV (Excel)\n");
    printf("0) Volver\n");
    ui_line();

    int op=0;
    if (!read_int_range(&op, "Opcion: ", 0, 2)) return;
    if (op==0) return;

    if (op==1) reporte_trimestral_pantalla(cfg);
    if (op==2) {
      ui_clear(); ui_header("EXPORTAR CSV");
      if (reporte_trimestral_export_csv(cfg, PATH_EXPORT_CSV)) {
        printf("Export OK: %s\n", PATH_EXPORT_CSV);
      } else {
        printf("No se pudo exportar.\n");
      }
      ui_pause();
    }
  }
}

/* =========================
   COSTURERO - FLOWS
   ========================= */


/* =========================
   DISENADOR - FLOW
   ========================= */
void disenador_adjuntar_imagen(Config* cfg, int idDisenador) {
  (void)cfg;
  ui_clear();
  ui_header("DISENADOR - ADJUNTAR IMAGEN A PEDIDO");

  pedidos_listar_por_estado(EST_EN_ESPERA);
  ui_line();

  int idp=0;
  if (!read_int_range(&idp, "ID pedido: ", 1, 100000000)) return;

  Pedido p; long posP=0;
  if (!pedidos_get_by_id((int32_t)idp, &p, &posP)) {
    printf("Pedido no existe.\n");
    ui_pause(); return;
  }
  if (p.estado != EST_EN_ESPERA) {
    printf("Solo se adjunta imagen cuando esta En espera.\n");
    ui_pause(); return;
  }

  char ruta[MAX_IMG];
  if (!read_line(ruta, sizeof(ruta), "Ruta/archivo de imagen (texto): ")) return;
  if (strlen(ruta) < 3) { printf("Ruta invalida.\n"); ui_pause(); return; }

  p.idDisenadorAsignado = idDisenador;
  strncpy(p.rutaImagenDiseno, ruta, sizeof(p.rutaImagenDiseno)-1);
  p.rutaImagenDiseno[sizeof(p.rutaImagenDiseno)-1] = '\0';
  p.fechaUltimoCambio = time(NULL);

  if (!pedidos_update_inplace(posP, &p)) {
    printf("Error guardando.\n");
    ui_pause(); return;
  }

  printf("Imagen adjuntada al pedido %d.\n", idp);
  ui_pause();
}

void menu_vendedor(AppContext* ctx, Config* cfg) {
  while (1) {
    ui_clear(); ui_header("VENDEDOR");
    printf("1) Cargar pedido\n");
    printf("2) Buscar cliente\n");
    printf("3) Alta cliente\n");
    printf("0) Volver\n"); ui_line();
    int op=0; if (!read_int_range(&op,"Opcion: ",0,3)) return; if (op==0) return;

    if (op==1) { ui_clear(); ui_header("CARGAR PEDIDO (VENDEDOR)"); admin_alta_pedido(ctx, cfg); }
    if (op==2) { clientes_buscar_por_nombre(ctx->path_clientes); }
    if (op==3) { admin_alta_cliente(ctx, cfg); }
  }
}

void cargar_pedido_rapido(AppContext* ctx, Config* cfg) {
  ui_clear(); ui_header("CARGAR PEDIDO RAPIDO");
  /* Reuse admin_alta_pedido flow for now */
  admin_alta_pedido(ctx, cfg);
}

/* =========================
   CLIENTE - CONSULTA
   ========================= */
void cliente_consultar(const char* pathClientes) {
  ui_clear();
  ui_header("CLIENTE - CONSULTA");
  int idc=0;
  if (!read_int_range(&idc, "ID cliente: ", 1, 100000000)) return;

  Cliente c;
  if (!clientes_get_by_id(pathClientes, (int)idc, &c)) {
    printf("Cliente no encontrado.\n");
    ui_pause(); return;
  }

  printf("Cliente: %s | Tel: %s\n", c.nombre, c.telefono);
  cliente_free(&c);

  FILE* f = fopen(PATH_PEDIDOS, "rb");
  if (!f) { printf("No hay pedidos.\n"); ui_pause(); return; }

  ui_line();
  printf("%-6s %-12s %-10s %-10s %-10s\n", "ID", "Estado", "Precio", "Pagado", "Deuda");
  ui_line();

  Pedido p;
  double deudaTotal=0.0;
  int count=0;
  while (fread(&p, sizeof(p), 1, f) == 1) {
    if (p.idCliente != (int)idc) continue;
    double deuda = (double)p.precioCobrado - (double)p.pagado;
    if (deuda < 0) deuda = 0;
    printf("%-6d %-12s %-10.2f %-10.2f %-10.2f\n",
      (int)p.idPedido, estado_to_str(p.estado), p.precioCobrado, p.pagado, (float)deuda);
    deudaTotal += deuda;
    count++;
  }
  fclose(f);

  if (!count) printf("(Sin pedidos)\n");
  printf("\nDeuda total: $%.2f\n", (float)deudaTotal);
  ui_pause();
}

/* =========================
   REPORTE TRIMESTRAL
   ========================= */
/* Calcula:
   - Cantidad terminada por tipo (5)
   - Tela real consumida (sum costoTelaReal) por trimestre (según fechaUltimoCambio del pedido cuando se termina)
   - Mano de obra: suma de pagos_costura en trimestre
   - Gastos generales: suma de gastos.dat en trimestre
   - Prorratea gastos generales por cantidad de trabajos terminados del trimestre (por unidad)
*/
void reporte_trimestral_core(int year, int quarter,
                                   int outCant[6],
                                   float* outCostoTela,
                                   float* outCostoManoObra,
                                   float* outGastos,
                                   float outCostoPorProducto[6],
                                   float outCostoUnitPorProducto[6]) {
  for (int i=0;i<6;i++){ outCant[i]=0; outCostoPorProducto[i]=0; outCostoUnitPorProducto[i]=0; }
  if (outCostoTela) *outCostoTela = 0;
  if (outCostoManoObra) *outCostoManoObra = 0;
  if (outGastos) *outGastos = 0;

  time_t start=0, endEx=0;
  quarter_range(year, quarter, &start, &endEx);

  /* 1) Recorrer pedidos terminados en rango */
  FILE* f = fopen(PATH_PEDIDOS, "rb");
  if (f) {
    Pedido p;
    while (fread(&p, sizeof(p), 1, f) == 1) {
      if (!(p.estado == EST_TERMINADO || p.estado == EST_ENTREGADO)) continue;
      /* usamos fechaUltimoCambio como fecha de "terminado" */
      if (p.fechaUltimoCambio < start || p.fechaUltimoCambio >= endEx) continue;

      if (p.idTipoProducto >=1 && p.idTipoProducto <=5) {
        outCant[p.idTipoProducto] += 1;
        outCostoPorProducto[p.idTipoProducto] += p.costoTelaReal; /* por ahora solo tela, mano de obra se suma luego */
      }
      if (outCostoTela) *outCostoTela += p.costoTelaReal;
    }
    fclose(f);
  }

  /* 2) Mano de obra (pagos) en rango */
  float mano = pagos_costura_sumar_en_rango(start, endEx);
  if (outCostoManoObra) *outCostoManoObra = mano;

  /* 3) Gastos generales en rango */
  float gastos = gastos_sumar_en_rango(start, endEx);
  if (outGastos) *outGastos = gastos;

  /* 4) Prorrateo:
        - mano de obra la prorrateamos por cantidad de trabajos terminados del trimestre
        - gastos generales también por cantidad de trabajos terminados del trimestre
     Para hacerlo simple:
        totalTrabTrim = suma(outCant[tipo])
        costoUnitMO = mano/totalTrabTrim
        costoUnitGastos = gastos/totalTrabTrim
        Luego para cada producto:
          costoTotalProd = costoTelaProd + cantProd*(costoUnitMO + costoUnitGastos)
  */
  int totalTrab=0;
  for (int i=1;i<=5;i++) totalTrab += outCant[i];

  float unitMO = (totalTrab>0) ? (mano / (float)totalTrab) : 0.0f;
  float unitG  = (totalTrab>0) ? (gastos / (float)totalTrab) : 0.0f;

  for (int i=1;i<=5;i++) {
    outCostoPorProducto[i] = outCostoPorProducto[i] + (float)outCant[i] * (unitMO + unitG);
    outCostoUnitPorProducto[i] = (outCant[i]>0) ? (outCostoPorProducto[i] / (float)outCant[i]) : 0.0f;
  }
}

void reporte_trimestral_pantalla(Config* cfg) {
  (void)cfg;
  ui_clear();
  ui_header("REPORTE TRIMESTRAL (PANTALLA)");

  int year=0, q=0;
  if (!read_int_range(&year, "Anio (ej 2026): ", 2000, 2100)) return;
  if (!read_int_range(&q, "Trimestre (1..4): ", 1, 4)) return;

  int cant[6];
  float costoTela=0, mano=0, gastos=0;
  float costoProd[6], unit[6];

  reporte_trimestral_core(year, q, cant, &costoTela, &mano, &gastos, costoProd, unit);

  time_t start=0,endEx=0;
  quarter_range(year,q,&start,&endEx);
  char fs[16], fe[16];
  {
    char tmp[32]; time_to_str(start,tmp,sizeof(tmp)); strncpy(fs,tmp,10); fs[10]='\0';
    time_to_str(endEx,tmp,sizeof(tmp)); strncpy(fe,tmp,10); fe[10]='\0';
  }

  printf("Periodo: %s (incl)  a  %s (excl)\n", fs, fe);
  ui_line();
  printf("Costo tela (real): $%.2f\n", costoTela);
  printf("Mano de obra (pagos): $%.2f\n", mano);
  printf("Gastos generales: $%.2f\n", gastos);

  int totalTrab=0; for(int i=1;i<=5;i++) totalTrab+=cant[i];
  printf("Trabajos terminados en trimestre: %d\n", totalTrab);

  ui_line();
  printf("%-12s %-8s %-14s %-14s\n","Producto","Cant","CostoTotal","CostoUnit");
  ui_line();
  for(int i=1;i<=5;i++){
    printf("%-12s %-8d %-14.2f %-14.2f\n", TIPOS[i-1].nombre, cant[i], costoProd[i], unit[i]);
  }

  ui_pause();
}

bool reporte_trimestral_export_csv(Config* cfg, const char* path) {
  (void)cfg;
  int year=0, q=0;
  if (!read_int_range(&year, "Anio (ej 2026): ", 2000, 2100)) return false;
  if (!read_int_range(&q, "Trimestre (1..4): ", 1, 4)) return false;

  int cant[6];
  float costoTela=0, mano=0, gastos=0;
  float costoProd[6], unit[6];

  reporte_trimestral_core(year, q, cant, &costoTela, &mano, &gastos, costoProd, unit);

  time_t start=0,endEx=0;
  quarter_range(year,q,&start,&endEx);
  char fs[16], fe[16];
  {
    char tmp[32]; time_to_str(start,tmp,sizeof(tmp)); strncpy(fs,tmp,10); fs[10]='\0';
    time_to_str(endEx,tmp,sizeof(tmp)); strncpy(fe,tmp,10); fe[10]='\0';
  }

  FILE* out = fopen(path, "w");
  if (!out) return false;

  /* CSV con ; para Excel en AR */
  fprintf(out, "Anio;Trimestre;Desde;Hasta;CostoTela;ManoObra;Gastos;Trabajos\n");
  int totalTrab=0; for(int i=1;i<=5;i++) totalTrab+=cant[i];
  fprintf(out, "%d;%d;%s;%s;%.2f;%.2f;%.2f;%d\n", year, q, fs, fe, costoTela, mano, gastos, totalTrab);

  fprintf(out, "\nProducto;Cantidad;CostoTotal;CostoUnit\n");
  for(int i=1;i<=5;i++){
    fprintf(out, "%s;%d;%.2f;%.2f\n", TIPOS[i-1].nombre, cant[i], costoProd[i], unit[i]);
  }

  fclose(out);
  return true;
}

/* =========================
   MENU ADMIN - FIN
   ========================= */

/* =========================
   LOGIN COSTURERO/DISENADOR
   ========================= */

/* =========================
   ADMIN - REPORTES
   ========================= */

/* =========================
   FIN FLOWS
   ========================= */
