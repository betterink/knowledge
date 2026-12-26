import type { Metadata } from "next";

import "./globals.css";

export const metadata: Metadata = {
  title: "Knowledge workspace",
  description: "Manage paired devices and inspect recognition runs",
};

export default function RootLayout({
  children,
}: Readonly<{
  children: React.ReactNode;
}>) {
  return (
    <html lang="en">
      <body className="root p-6 pb-0 max-md:p-0">{children}</body>
    </html>
  );
}
