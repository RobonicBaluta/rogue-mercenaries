// Shared by the season tests: a real-shaped Ko-fi webhook and Steam's OpenID redirect back.
import { functionUrl, returnTo } from "../../functions/_shared/season.ts";

export const KOFI = {
  verification_token: "4f3c2b1a-0000-4000-8000-00000000beef",
  message_id: "3a1fac0c-f960-4506-a60e-824979a74e74",
  timestamp: "2026-12-10T16:10:46Z",
  type: "Donation",
  is_public: true,
  from_name: "Jo Example",
  message: "Good luck with the season! My tag is rm-7k2qx",
  amount: "5.00",
  url: "https://ko-fi.com/Home/CoffeeShop?txid=00000000-1111-2222-3333-444444444444",
  email: "jo.example@example.com",
  currency: "EUR",
  is_subscription_payment: false,
  is_first_subscription_payment: false,
  kofi_transaction_id: "00000000-1111-2222-3333-444444444444",
  shop_items: null,
  tier_name: null,
  shipping: null,
};

export function kofiBody(over: Record<string, unknown> = {}): string {
  return new URLSearchParams({ data: JSON.stringify({ ...KOFI, ...over }) }).toString();
}

export const BASE = "https://thnvcpqrmradrzxktisc.supabase.co";
export const LINK = functionUrl(BASE, "steam-link");
export const STEAM_ID = "76561198012345678";

/** Steam's redirect back, as it arrives (fields as Steam signs them). */
export function steamBack(code: string, over: Record<string, string | null> = {}): URLSearchParams {
  const claimed = `https://steamcommunity.com/openid/id/${STEAM_ID}`;
  const q = new URLSearchParams({
    c: code,
    back: "1",
    "openid.ns": "http://specs.openid.net/auth/2.0",
    "openid.mode": "id_res",
    "openid.op_endpoint": "https://steamcommunity.com/openid/login",
    "openid.claimed_id": claimed,
    "openid.identity": claimed,
    "openid.return_to": returnTo(LINK, code),
    "openid.response_nonce": "2026-12-10T16:00:00ZaBcDeF",
    "openid.assoc_handle": "1234567890",
    "openid.signed": "signed,op_endpoint,claimed_id,identity,return_to,response_nonce,assoc_handle",
    "openid.sig": "c2lnbmF0dXJl",
  });
  for (const [k, v] of Object.entries(over)) v === null ? q.delete(k) : q.set(k, v);
  return q;
}
