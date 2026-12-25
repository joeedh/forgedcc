// The index of what a script can call, for the MCP server's tool script_api (docs/mcp.md): every value that the libraries
// cdcc and forgedcc export, with its signature, its comment and the types that the signature names.
//
//   node script-api.mjs <the generated bindings' folder> <the .json file to write>
//
// It reads the libraries' sources with the TypeScript compiler. tools/headless.mjs runs it when it makes a bundle. The
// format is ScriptApi in source/forgedcc/ts/headless/mcp/script_api.ts.
import {writeFileSync} from 'node:fs'
import {createRequire} from 'node:module'
import {join, resolve, sep} from 'node:path'

import {coredccScript, forgedccTs, root, testsNode, typePaths} from './bundle-ts.mjs'

const ts = createRequire(join(testsNode, 'package.json'))('typescript')
const [gen, outfile] = process.argv.slice(2)

const program = ts.createProgram([coredccScript, forgedccTs], {
  target: ts.ScriptTarget.ES2022,
  module: ts.ModuleKind.ESNext,
  moduleResolution: ts.ModuleResolutionKind.Bundler,
  strict: true,
  noEmit: true,
  skipLibCheck: true,
  allowImportingTsExtensions: true,
  lib: ['lib.es2022.d.ts', 'lib.esnext.disposable.d.ts'],
  types: [],
  paths: typePaths(gen),
})
const checker = program.getTypeChecker()

/* The generated bindings and TypeScript's own library are not explained: a script needs neither. */
const inside = (folder) => (file) => resolve(file.fileName).startsWith(resolve(folder) + sep)
const isGenerated = inside(gen)
const isOurs = (file) => inside(root)(file) && !isGenerated(file) && !file.fileName.includes('/node_modules/') && !file.isDeclarationFile

const unaliased = (symbol) => (symbol.flags & ts.SymbolFlags.Alias ? checker.getAliasedSymbol(symbol) : symbol)

/** A comment as plain text, with its line breaks. */
const commentOf = (symbol) => ts.displayPartsToString(symbol.getDocumentationComment(checker)).trim()

/** The source from @p start to the node's end, moved to the left margin. */
function sourceText(node, start) {
  const file = node.getSourceFile()
  const line = file.text.lastIndexOf('\n', start) + 1
  const indent = /^ */.exec(file.text.slice(line))[0]
  return file.text.slice(start, node.end).replaceAll('\r', '').replaceAll(`\n${indent}`, '\n')
}

/** Its comment as it is in the source, on lines of its own; nothing if it has none. */
function sourceComment(node) {
  const comment = ts.getJSDocCommentsAndTags(node).find((c) => ts.isJSDoc(c))
  return comment ? `${sourceText(comment, comment.pos)}\n` : ''
}

const typeText = (node, type) => (node ? sourceText(node, node.getStart()) : checker.typeToString(type, undefined, ts.TypeFormatFlags.NoTruncation))

const paramText = (p) => {
  const mark = p.questionToken || p.initializer ? '?' : ''
  return `${p.dotDotDotToken ? '...' : ''}${p.name.getText()}${mark}: ${typeText(p.type, checker.getTypeAtLocation(p))}`
}

/** What follows a function's name: its type parameters, its parameters and what it returns. */
function signature(fn) {
  const generic = fn.typeParameters ? `<${fn.typeParameters.map((t) => t.getText()).join(', ')}>` : ''
  const params = `${generic}(${fn.parameters.map(paramText).join(', ')})`
  if (ts.isConstructorDeclaration(fn)) return params
  return `${params}: ${typeText(fn.type, checker.getReturnTypeOfSignature(checker.getSignatureFromDeclaration(fn)))}`
}

const isHidden = (member) =>
  (ts.getCombinedModifierFlags(member) & (ts.ModifierFlags.Private | ts.ModifierFlags.Protected)) !== 0 ||
  (member.name && ts.isPrivateIdentifier(member.name)) ||
  ts.getJSDocTags(member).some((t) => t.tagName.text === 'internal')

/** The members of a class that a script can use, without their code. */
function classMembers(node) {
  const members = []
  for (const member of node.members) {
    if (isHidden(member) || ts.isSetAccessor(member) || ts.isClassStaticBlockDeclaration(member)) continue
    /* Of overloads, only those without code are for callers. */
    if (member.body && node.members.some((m) => m !== member && !m.body && ts.isMethodDeclaration(m) && m.name.getText() === member.name?.getText())) continue
    const flags = ts.getCombinedModifierFlags(member)
    const prefix = flags & ts.ModifierFlags.Static ? 'static ' : ''
    const readonly = ts.isGetAccessor(member) || flags & ts.ModifierFlags.Readonly ? 'readonly ' : ''
    let text
    if (ts.isConstructorDeclaration(member)) text = `constructor${signature(member)}`
    else if (ts.isMethodDeclaration(member)) text = `${member.name.getText()}${signature(member)}`
    else text = `${readonly}${member.name.getText()}${member.questionToken ? '?' : ''}: ${typeText(member.type, checker.getTypeAtLocation(member))}`
    members.push(sourceComment(member) + prefix + text)
  }
  return members
}

/** An interface, a type or a class as a declaration, with the comments of its members. */
function declarationText(node, name) {
  if (ts.isClassDeclaration(node)) {
    const generic = node.typeParameters ? `<${node.typeParameters.map((t) => t.getText()).join(', ')}>` : ''
    const heritage = (node.heritageClauses ?? []).map((h) => ` ${h.getText()}`).join('')
    const members = classMembers(node).map((m) => `  ${m.replaceAll('\n', '\n  ')}\n`)
    return `class ${name}${generic}${heritage} {\n${members.join('')}}`
  }
  if (ts.isEnumDeclaration(node)) return `enum ${name} {${node.members.map((m) => m.name.getText()).join(', ')}}`
  return sourceText(node, node.getStart()).replace(/^export /, '')
}

/* ---- the types that a text names ---- */

const types = {}
const typeNames = new Map()

/** The name under which a type is in the index. Two types of one name, in different files, are told apart by a number. */
function addType(symbol) {
  const known = typeNames.get(symbol)
  if (known) return known
  const node = symbol.declarations?.find((d) => ts.isInterfaceDeclaration(d) || ts.isTypeAliasDeclaration(d) || ts.isClassDeclaration(d))
  if (!node || !isOurs(node.getSourceFile())) return undefined
  let name = symbol.name
  for (let i = 2; Object.hasOwn(types, name); i++) name = `${symbol.name}#${i}`
  typeNames.set(symbol, name)
  types[name] = {comment: commentOf(symbol), text: declarationText(node, symbol.name), uses: []}
  types[name].uses = typesNamedIn(node)
  return name
}

/** The types that a declaration names where a caller sees it: not in its code, nor in its private members. */
function typesNamedIn(node) {
  const names = new Set()
  const visit = (n) => {
    if (ts.isBlock(n) || n.parent.initializer === n || (ts.isClassElement(n) && isHidden(n))) return
    if (ts.isTypeReferenceNode(n) || ts.isExpressionWithTypeArguments(n)) {
      const symbol = checker.getSymbolAtLocation(ts.isTypeReferenceNode(n) ? n.typeName : n.expression)
      const name = symbol && addType(unaliased(symbol))
      if (name) names.add(name)
    }
    ts.forEachChild(n, visit)
  }
  ts.forEachChild(node, visit)
  return [...names]
}

/* ---- what the libraries export ---- */

/** The functions that a declaration makes: itself and its overloads, or the one that a constant holds. */
function functionsOf(symbol) {
  const declared = symbol.declarations.filter(ts.isFunctionDeclaration)
  if (declared.length > 0) return declared.length > 1 ? declared.filter((d) => !d.body) : declared
  const held = symbol.valueDeclaration.initializer
  return held && (ts.isArrowFunction(held) || ts.isFunctionExpression(held)) ? [held] : []
}

function describe(name, symbol) {
  const comment = commentOf(symbol)
  const node = symbol.valueDeclaration
  const functions = functionsOf(symbol)
  if (functions.length > 0) {
    const uses = [...new Set(functions.flatMap(typesNamedIn))]
    return {name, kind: 'function', text: functions.map((f) => name + signature(f)).join('\n'), comment, uses}
  }
  if (ts.isClassDeclaration(node)) return {name, kind: 'class', text: declarationText(node, name), comment, uses: typesNamedIn(node)}
  if (ts.isEnumDeclaration(node)) return {name, kind: 'constant', text: declarationText(node, name), comment, uses: []}
  return {name, kind: 'constant', text: `${name}: ${typeText(node.type, checker.getTypeAtLocation(node))}`, comment, uses: typesNamedIn(node)}
}

const values = new Map()
for (const [library, entry] of [['cdcc', coredccScript], ['forgedcc', forgedccTs]]) {
  for (const exported of checker.getExportsOfModule(checker.getSymbolAtLocation(program.getSourceFile(entry)))) {
    const symbol = unaliased(exported)
    const name = `${library}.${exported.name}`
    if (!(symbol.flags & ts.SymbolFlags.Value)) addType(symbol)
    else if (values.has(symbol)) values.get(symbol).also = name
    else values.set(symbol, describe(name, symbol))
  }
}
writeFileSync(outfile, JSON.stringify({values: [...values.values()], types}))
