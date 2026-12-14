import type { Metadata } from 'next';
import { Demo } from '@/components/demo';

export const metadata: Metadata = {
  title: 'Drive demo',
  description: 'The drive recorded on QNX OS 8.0, replayed in the real dashboard: jump to every fault, or play it on Linux.',
};

export default function DemoPage() {
  return <Demo />;
}
