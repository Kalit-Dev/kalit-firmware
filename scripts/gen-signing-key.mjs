#!/usr/bin/env node
// Release signing key generator (Ed25519). Run ONCE, offline.
//   node scripts/gen-signing-key.mjs <private-key.pem>
// Writes the private key (PEM, mode 0600) and prints the public key as 64 hex chars.
//  - Private key: GitHub secret KALIT_RELEASE_SIGNING_KEY (Settings -> Secrets -> Actions). Never commit it.
//  - Public key: kalit-extension/src/shared/api/firmware/signing-key.ts (RELEASE_PUBLIC_KEY_HEX).
import { generateKeyPairSync } from "node:crypto";
import { existsSync, writeFileSync } from "node:fs";

const out = process.argv[2];
if (!out) {
  console.error("usage: node scripts/gen-signing-key.mjs <private-key.pem>");
  process.exit(2);
}
if (existsSync(out)) {
  console.error(`${out} already exists; refusing to overwrite`);
  process.exit(1);
}
const { privateKey, publicKey } = generateKeyPairSync("ed25519");
writeFileSync(out, privateKey.export({ type: "pkcs8", format: "pem" }), { mode: 0o600 });
const pubHex = Buffer.from(publicKey.export({ format: "jwk" }).x, "base64url").toString("hex");
console.log(`private key written: ${out}`);
console.log(`public key (hex):    ${pubHex}`);
