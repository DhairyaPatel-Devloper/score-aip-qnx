import type { Metadata } from 'next';
import { Gallery } from '@/components/gallery';

export const metadata: Metadata = {
  title: 'Gallery',
  description: "Twinlane's story in twelve pictures, every number read from the QNX run.",
};

export default function GalleryPage() {
  return <Gallery />;
}
