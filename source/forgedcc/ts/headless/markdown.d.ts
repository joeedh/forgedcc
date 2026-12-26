/** esbuild puts a Markdown file into the bundle as its text (tools/bundle-ts.mjs). */
declare module '*.md' {
  const text: string
  export default text
}
