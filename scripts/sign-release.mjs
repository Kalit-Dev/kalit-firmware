#!/usr/bin/env node
// Signs release/assets/SHA256SUMS with the Ed25519 release key -> SHA256SUMS.sig (raw 64 bytes).
//   KALIT_RELEASE_SIGNING_KEY="$(cat private-key.pem)" node scripts/sign-release.mjs [assets-dir]
//   (or: node scripts/sign-release.mjs [assets-dir] --key private-key.pem)
// The extension verifies this signature against its pinned public key, then checks every file against SHA256SUMS.
import { createPrivateKey, createPublicKey, sign, verify } from "node:crypto";
import { readFileSync, writeFileSync } from "node:fs";
import path from "node:path";

const args = process.argv.slice(2);
const keyIdx = args.indexOf("--key");
const keyFile = keyIdx >= 0 ? args.splice(keyIdx, 2)[1] : undefined;
const dir = args[0] ?? "release/assets";

const pem = keyFile ? readFileSync(keyFile, "utf8") : process.env.KALIT_RELEASE_SIGNING_KEY;
if (!pem) {
  console.error("signing key missing: set KALIT_RELEASE_SIGNING_KEY or pass --key <pem>");
  process.exit(2);
}
const privateKey = createPrivateKey(pem);
if (privateKey.asymmetricKeyType !== "ed25519") {
  console.error("key is not Ed25519");
  process.exit(2);
}

const sums = readFileSync(path.join(dir, "SHA256SUMS"));
const signature = sign(null, sums, privateKey);
if (!verify(null, sums, createPublicKey(privateKey), signature)) throw new Error("self-check failed");
writeFileSync(path.join(dir, "SHA256SUMS.sig"), signature);
const pubHex = Buffer.from(createPublicKey(privateKey).export({ format: "jwk" }).x, "base64url").toString("hex");
console.log(`signed ${dir}/SHA256SUMS -> SHA256SUMS.sig (public key ${pubHex})`);
