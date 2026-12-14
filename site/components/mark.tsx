/** Twinlane's mark: two lanes running to the horizon, the safety lane yellow. */
export function Mark({ size = 22 }: { size?: number }) {
  return (
    <svg width={size} height={size} viewBox="0 0 64 64" aria-hidden="true">
      <path d="M6,58 L29,58 L30.6,6 L22,6Z" fill="#FFD400" />
      <path d="M35,58 L58,58 L42,6 L33.4,6Z" fill="#F3F5F6" />
    </svg>
  );
}
