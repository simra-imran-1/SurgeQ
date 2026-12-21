export function Logo({ size = 26 }: { size?: number }) {
  return (
    <svg width={size} height={size} viewBox="0 0 32 32" aria-hidden="true" style={{ display: "block" }}>
      <g stroke="#E05A33" strokeWidth="3.2" strokeLinecap="round">
        <path d="M16 16 L16 5" /><path d="M16 16 L26 10.5" /><path d="M16 16 L26 21.5" /><path d="M16 16 L16 27" />
      </g>
      <circle cx="16" cy="16" r="2.8" fill="#ECEBE6" />
    </svg>
  );
}
