import { createElement } from 'react';
import { HugeiconsIcon } from '@hugeicons/react';
import {
  Activity01Icon, Alert02Icon, ApiIcon, BookOpen01Icon, Brain01Icon, Car01Icon, ChartLineData01Icon, CheckmarkBadge01Icon,
  ComputerTerminal01Icon, CpuIcon, DashboardSpeed01Icon, File01Icon, Flag01Icon, Home01Icon, Idea01Icon, Layers01Icon,
  LockIcon, PackageIcon, RefreshIcon, Road01Icon, Rocket01Icon, Route01Icon, Shield01Icon, SourceCodeIcon,
  StopWatchIcon, TeachingIcon, WorkflowSquare01Icon,
} from '@hugeicons/core-free-icons';

// Icons the pages and folders name in their frontmatter or meta.json (`icon: Car`).
const ICONS = {
  Activity: Activity01Icon, Alert: Alert02Icon, Api: ApiIcon, Book: BookOpen01Icon, Brain: Brain01Icon, Car: Car01Icon,
  Chart: ChartLineData01Icon, Badge: CheckmarkBadge01Icon, Terminal: ComputerTerminal01Icon, Cpu: CpuIcon,
  Dashboard: DashboardSpeed01Icon, File: File01Icon, Flag: Flag01Icon, Home: Home01Icon, Idea: Idea01Icon,
  Layers: Layers01Icon, Lock: LockIcon, Package: PackageIcon, Refresh: RefreshIcon, Road: Road01Icon,
  Rocket: Rocket01Icon, Route: Route01Icon, Shield: Shield01Icon, Code: SourceCodeIcon, Clock: StopWatchIcon,
  Teach: TeachingIcon, Workflow: WorkflowSquare01Icon,
} as const;

export function icon(name: string | undefined) {
  if (!name || !(name in ICONS)) return;
  return createElement(HugeiconsIcon, { icon: ICONS[name as keyof typeof ICONS], size: 16, strokeWidth: 1.8 });
}
