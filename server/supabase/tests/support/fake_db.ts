// A small in-memory stand-in for the supabase-js admin client, enough for functions/_shared/season.ts: from(table) with
// select / insert / update / upsert / delete, the filters eq, neq, in, is, gt, gte, lt, lte, like, order, limit, range,
// single, maybeSingle, count with head, `alias:column->key` in a select; unique columns, one or several joined by + (23505 like Postgres); rpc(name)
// answered by the test's own handlers. Not PostgREST: only what the season code uses.

type Row = Record<string, any>;
type Filter = (r: Row) => boolean;
type Result = { data: any; error: { code?: string; message: string } | null; count?: number | null };

export class FakeDb {
  tables: Record<string, Row[]> = {};
  unique: Record<string, string[]> = {};
  rpcs: Record<string, (args: Record<string, any>, db: FakeDb) => unknown> = {};
  calls: string[] = [];
  now = "2026-12-10T12:00:00.000Z";
  maxRows = 1000; // PostgREST's most rows an answer (db-max-rows): a longer read must page with range
  private seq = 1000;

  constructor(init: { tables?: Record<string, Row[]>; unique?: Record<string, string[]>; rpcs?: FakeDb["rpcs"] } = {}) {
    for (const [k, v] of Object.entries(init.tables ?? {})) this.tables[k] = v.map((r) => ({ ...r }));
    this.unique = {
      ledger: ["id", "ref"], link_codes: ["code"], payments: ["id"], players: ["id", "tag"], discord_links: ["tag", "discord_user"], looks: ["wallet"],
      owned: ["wallet+item"], ach_claims: ["wallet+id"], ach_earned: ["wallet+id"], ach_awards: ["wallet+id+ref"], ach_checked: ["what"],
      ach_day_top: ["day+wallet"], event_done: ["wallet+mission"], ...(init.unique ?? {}),
    };
    this.rpcs = init.rpcs ?? {};
  }

  rows(table: string): Row[] {
    return (this.tables[table] ??= []);
  }

  from(table: string) {
    return new Query(this, table);
  }

  rpc(name: string, args: Record<string, any> = {}): Promise<Result> {
    this.calls.push(`rpc ${name}`);
    const h = this.rpcs[name];
    if (!h) return Promise.resolve({ data: null, error: { message: `no rpc ${name}` } });
    try {
      return Promise.resolve({ data: h(args, this), error: null });
    } catch (e) {
      return Promise.resolve({ data: null, error: { message: String(e) } });
    }
  }

  nextId(): number {
    return ++this.seq;
  }

  /** Would `row` clash with another row of `table` on a unique column? */
  clash(table: string, row: Row, except?: Row): string | null {
    for (const col of this.unique[table] ?? []) {
      if (!hasKey(row, col)) continue;
      if (this.rows(table).some((r) => r !== except && sameKey(r, row, col))) return col;
    }
    return null;
  }
}

// A unique key: one column, or several joined by "+" (a composite primary key such as "wallet+id").
function hasKey(row: Row, key: string): boolean {
  return key.split("+").every((c) => row[c] !== undefined && row[c] !== null);
}
function sameKey(a: Row, b: Row, key: string): boolean {
  return key.split("+").every((c) => a[c] === b[c]);
}

function likeToRegex(pattern: string, flags = ""): RegExp {
  const body = pattern.replace(/[.*+?^${}()|[\]\\]/g, "\\$&").replace(/%/g, ".*").replace(/_/g, ".");
  return new RegExp("^" + body + "$", flags);
}

function project(row: Row, cols: string): Row {
  if (cols.trim() === "*" || cols.trim() === "") return { ...row };
  const out: Row = {};
  for (const part of cols.split(",").map((s) => s.trim()).filter(Boolean)) {
    const [alias, expr] = part.includes(":") ? part.split(":") : [null, part];
    const [col, ...path] = expr.split("->");
    let v = row[col.trim()];
    for (const k of path) v = v == null ? null : v[k.trim()];
    out[(alias ?? path.at(-1) ?? col).trim()] = v === undefined ? null : v;
  }
  return out;
}

class Query implements PromiseLike<Result> {
  private op: "select" | "insert" | "update" | "upsert" | "delete" = "select";
  private cols = "*";
  private returning: string | null = null;
  private filters: Filter[] = [];
  private orders: [string, boolean][] = [];
  private lim: number | null = null;
  private rng: [number, number] | null = null;
  private mode: "many" | "single" | "maybe" = "many";
  private head = false;
  private counting = false;
  private payload: Row[] = [];
  private patch: Row = {};
  private onConflict: string | null = null;
  private ignoreDup = false;

  private db: FakeDb;
  private table: string;

  constructor(db: FakeDb, table: string) {
    this.db = db;
    this.table = table;
  }

  select(cols = "*", opts: { count?: string; head?: boolean } = {}) {
    if (this.op === "select") this.cols = cols;
    else this.returning = cols;
    this.head = !!opts.head;
    this.counting = !!opts.count;
    return this;
  }
  insert(rows: Row | Row[]) {
    this.op = "insert";
    this.payload = Array.isArray(rows) ? rows : [rows];
    return this;
  }
  upsert(rows: Row | Row[], opts: { onConflict?: string; ignoreDuplicates?: boolean } = {}) {
    this.op = "upsert";
    this.payload = Array.isArray(rows) ? rows : [rows];
    this.onConflict = opts.onConflict ?? "id";
    this.ignoreDup = !!opts.ignoreDuplicates;
    return this;
  }
  update(patch: Row) {
    this.op = "update";
    this.patch = patch;
    return this;
  }
  delete() {
    this.op = "delete";
    return this;
  }
  eq(c: string, v: unknown) {
    this.filters.push((r) => r[c] === v);
    return this;
  }
  neq(c: string, v: unknown) {
    this.filters.push((r) => r[c] !== v);
    return this;
  }
  in(c: string, vs: unknown[]) {
    this.filters.push((r) => vs.includes(r[c]));
    return this;
  }
  is(c: string, v: null | boolean) {
    this.filters.push((r) => (r[c] ?? null) === v);
    return this;
  }
  gt(c: string, v: any) {
    this.filters.push((r) => r[c] > v);
    return this;
  }
  gte(c: string, v: any) {
    this.filters.push((r) => r[c] >= v);
    return this;
  }
  lt(c: string, v: any) {
    this.filters.push((r) => r[c] < v);
    return this;
  }
  lte(c: string, v: any) {
    this.filters.push((r) => r[c] <= v);
    return this;
  }
  like(c: string, p: string) {
    const re = likeToRegex(p);
    this.filters.push((r) => typeof r[c] === "string" && re.test(r[c]));
    return this;
  }
  ilike(c: string, p: string) {
    const re = likeToRegex(p, "i");
    this.filters.push((r) => typeof r[c] === "string" && re.test(r[c]));
    return this;
  }
  order(c: string, opts: { ascending?: boolean } = {}) {
    this.orders.push([c, opts.ascending !== false]);
    return this;
  }
  limit(n: number) {
    this.lim = n;
    return this;
  }
  range(a: number, b: number) {
    this.rng = [a, b];
    return this;
  }
  single() {
    this.mode = "single";
    return this;
  }
  maybeSingle() {
    this.mode = "maybe";
    return this;
  }

  then<A = Result, B = never>(ok?: ((v: Result) => A | PromiseLike<A>) | null, bad?: ((e: unknown) => B | PromiseLike<B>) | null): PromiseLike<A | B> {
    return Promise.resolve().then(() => this.run()).then(ok, bad);
  }

  private match(): Row[] {
    return this.db.rows(this.table).filter((r) => this.filters.every((f) => f(r)));
  }

  private shape(rows: Row[], cols: string | null): Result {
    let out = rows.slice();
    for (const [c, asc] of this.orders.slice().reverse()) {
      out.sort((a, b) => (a[c] === b[c] ? 0 : (a[c] < b[c] ? -1 : 1) * (asc ? 1 : -1)));
    }
    const count = out.length;
    if (this.rng) out = out.slice(this.rng[0], this.rng[1] + 1);
    if (this.lim !== null) out = out.slice(0, this.lim);
    out = out.slice(0, this.db.maxRows);
    const data = cols === null ? null : out.map((r) => project(r, cols));
    if (this.head) return { data: null, error: null, count };
    if (this.mode === "many") return { data, error: null, count: this.counting ? count : null };
    if (data && data.length > 1) return { data: null, error: { code: "PGRST116", message: "more than one row" } };
    if (this.mode === "single" && (!data || data.length !== 1)) return { data: null, error: { code: "PGRST116", message: "not one row" } };
    return { data: data?.[0] ?? null, error: null };
  }

  private run(): Result {
    const db = this.db;
    db.calls.push(`${this.op} ${this.table}`);
    const rows = db.rows(this.table);
    switch (this.op) {
      case "select":
        return this.shape(this.match(), this.cols);
      case "insert": {
        const made: Row[] = [];
        for (const p of this.payload) {
          const row = { ...p };
          if (this.table === "ledger") {
            row.id ??= db.nextId();
            row.created_at ??= db.now;
          }
          const col = db.clash(this.table, row) ??
            (db.unique[this.table] ?? []).find((c) => hasKey(row, c) && made.some((m) => sameKey(m, row, c))) ?? null;
          if (col) return { data: null, error: { code: "23505", message: `duplicate ${this.table}.${col}` } };
          made.push(row);
        }
        rows.push(...made);
        return this.shape(made, this.returning);
      }
      case "upsert": {
        const out: Row[] = [];
        for (const p of this.payload) {
          const key = this.onConflict!.split(",").map((c) => c.trim()).join("+");  // "wallet,id": both columns
          const had = rows.find((r) => sameKey(r, p, key));
          if (had) {
            if (this.ignoreDup) continue;
            Object.assign(had, p);
            out.push(had);
          } else {
            const row = { ...p };
            if (this.table === "ledger") {
              row.id ??= db.nextId();
              row.created_at ??= db.now;
            }
            const col = db.clash(this.table, row);
            if (col) return { data: null, error: { code: "23505", message: `duplicate ${this.table}.${col}` } };
            rows.push(row);
            out.push(row);
          }
        }
        return this.shape(out, this.returning);
      }
      case "update": {
        const hit = this.match();
        for (const r of hit) {
          const col = db.clash(this.table, { ...r, ...this.patch }, r);
          if (col && this.patch[col] !== undefined) return { data: null, error: { code: "23505", message: `duplicate ${this.table}.${col}` } };
        }
        for (const r of hit) Object.assign(r, this.patch);
        return this.shape(hit, this.returning);
      }
      case "delete": {
        const hit = this.match();
        db.tables[this.table] = rows.filter((r) => !hit.includes(r));
        return this.shape(hit, this.returning);
      }
    }
  }
}
