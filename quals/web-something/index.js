const express = require("express");
const { z } = require("zod");

const app = express();
const PORT = 3000;
const CSP_OPTIONS = new Map([
  ["none", "script-src 'none'"],
  ["self", "script-src 'self'"],
  ["unsafe", "script-src 'unsafe-inline'"],
]);
const FLAG = process.env.FLAG;
if (!FLAG) {
  throw new Error("FLAG is not set");
}

app.set("view engine", ".ejs");
app.use(express.json());
app.use(require("cookie-parser")());
app.use(require("morgan")('dev'));

const posts = new Map();

const Post = z.object({
  title: z.string(),
  csp: z.enum(["none", "self", "unsafe"]),
  date: z.iso.date(),  // TODO: implement scheduling
  html: z.string(),
});

app.use((req, res, next) => {
  res.setHeader("X-Frame-Options", "DENY");
  res.setHeader("X-Content-Type-Options", "nosniff");
  res.setHeader("Cache-Control", "no-store");
  next();
});

function isAdmin(req) {
  return req.cookies.flag === FLAG;
}

app.get("/", (req, res) => {
  res.render("index", { isAdmin: isAdmin(req) });
});

app.use(express.static("public"));

app.post("/", (req, res) => {
  const post = Post.parse(req.body);

  if (!isAdmin(req) && post.csp === "unsafe") {
    res.status(403).json({ error: "Unsafe CSP is not allowed for non-admin users" });
    return;
  }

  post.csp = CSP_OPTIONS.get(post.csp);
  post.id = crypto.randomUUID();

  posts.set(post.id, post);
  res.json({ url: `/render/${post.id}` });
});

app.get("/render/:id", (req, res) => {
  const post = posts.get(req.params.id);
  if (!post) {
    res.status(404).render("error", { status: 404, message: "Post not found" });
    return;
  }
  res.setHeader("Content-Security-Policy", post.csp);
  res.render("post", { ...post });
});

app.get("/jsonp/:id", (req, res) => {
  const callback = req.query[app.get('jsonp callback name')];
  if (!callback || !callback.match(/^[\w.]+$/)) {
    res.status(400).render("error", { status: 400, message: "Invalid callback" });
    return;
  }
  const post = posts.get(req.params.id);
  if (!post) {
    res.status(404).render("error", { status: 404, message: "Post not found" });
    return;
  }
  res.jsonp(post);
});

app.listen(PORT)
  .on("error", console.error)
  .on("listening", () => {
    console.log(`Server is running on port ${PORT}`);
  });