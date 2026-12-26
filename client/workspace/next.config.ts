import type { NextConfig } from "next";

const nextConfig: NextConfig = {
  output: "standalone",
  // Development otherwise keeps fetched pairing codes
  experimental: { serverComponentsHmrCache: false },
};

export default nextConfig;
