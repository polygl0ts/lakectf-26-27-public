from tqdm import tqdm

def BaseP(Field, e):
    auxF.<X> = Field
    p = auxF.characteristic()
    power = auxF(1)
    res = 0
    while e > 0:
        res += power * auxF(e % p)
        power *= auxF(X)
        e = e // p
    return res


def Decrypt( publicKey, verbose=True):
    
    def Verb(msg):
        if verbose:
            print(msg)
    
    Verb("Initializing...")
    
    
    M = publicKey
    
    Field = M.base_ring()
    (k,n) = M.dimensions()
    q = Field.order()
    c = Field.characteristic() # probably 2
    e = log_b(q,c)   # q = c ^ e 
    
    
    Verb("Computing echelon matrix...")
    b = M.echelon_form()
    
    Verb("Computing alpha...")
    
    c = [ b[i,k] for i in range(k) ]
    
    ratio = c[0] / c[1]
    Verb( "Ratio  = " + str(ratio) )
    alphak = -ratio / ( (b[0,k+1] / b[1,k+1]) - ratio)
    
    alpha = [ Field(0), Field(1)] \
          + [ alphak - c[i] * alphak * b[0,k+1] / c[0] / b[i,k+1]  for i in range(2,k)] \
          + [Field(0)] \
          + [ -ratio / ( (b[0,j] / b[1,j]) - ratio) for j in range(k+1,n) ]
    
    
    
    # astuce pour trouver un élément différent des autres ? dans un corps
    
    tab = [ True for i in range(q) ]
    for el in alpha:
        tab[ int(el) ] = False
    
    i = 0
    while not tab[i]:
        i+=1
    
    
    ar = BaseP(Field , i)
    
    # ar = Field(i)
    # Field.fetch_int(i)
    
    # Simplifier le code ci dessus
    
    
    alpha = [ 1/ (ar -  el) for el in alpha]
    alpha[k] = 0
    
    Verb("Possible alpha vector found.")
    
    
    Verb("Computing x vector")
    def L(i, j):
        res = 1
        for l in range(k):
            if (l != i):
                res *= (alpha[j] - alpha[l])
        return res
    
    x =   [ L(j, k) / L(j,j) / b[j,k] for j in range(k) ]
    x +=  [ b[0,j] / b[0,k] * L(0, k) / L(0, j)  for j in range(k,n)]
    
    
    
    # ~ Verb("Computing Gpp...")
    # ~ Gpp = MatrixSpace(Field, k, k)()
    # ~ for i in range(k):
        # ~ for j in range(k):
            # ~ Gpp[i,j] = x[j] * alpha[j] ^ i
    
    
    # ~ Verb("Computing H matrix...")
    # ~ H = M[0:k,0:k] * Gpp^(-1)
    
    # ~ print(x,alpha)
    Code=MatrixSpace(Field, k, n)()
    for i in range(k):
        for j in range(n):
            Code[i,j] = x[j] * alpha[j] ^ i
    
    assert(Code.echelon_form()==M.echelon_form())
    
    return x,alpha


q=65537
F = GF(q)
k=20
n=k*k*2

def product_code(A,B):
	if A.nrows()==A.ncols():
		return A
	if B.nrows()==B.ncols():
		return B
	res=[]
	for u in A:
		for v in B:
			w=[a*b for (a,b) in zip(u,v)]
			res.append(w)
	res=Matrix(res)
	res.echelonize()
	res=res[:res.rank()]
	return res

def power_code(C,exp):
	if exp==1:
		return C
	if exp%2==1:
		return product_code(C,power_code(C,exp-1))
	
	A=product_code(C,C)
	return power_code(A,exp//2)

from output import samples,enc
import itertools


# ~ Gmatrix=Matrix(F,k,n,Gmatrix)
# ~ corrected=Matrix(corrected).transpose()

# ~ XX,AA=Decrypt(Gmatrix)
# ~ Gmatrix=[[XX[i]*pow(AA[i],j) for j in range(k)] for i in range(n)]
# ~ Gmatrix=Matrix(Gmatrix)
# ~ print(Gmatrix)

# ~ beta,alpha=Decrypt(Gmatrix)

# ~ print(beta,alpha)

C=Matrix(F,samples)
CORIGINAL=C
l=7

for pi in range(0,n):
	if binomial(l+pi-1,pi)>=C.ncols():
		break


print(pi,binomial(l+pi-1,pi),C.ncols())

# ~ print(power_code(C[:l],pi).nrows())

# ~ C=C[:l]

def attack(C):
	R=PolynomialRing(F,'y',C.nrows())
	x=R.gens()

	C2=Matrix(R,C).augment(vector(x))
	Vc=[]
	Mt=[]
	for a in tqdm(list(itertools.combinations_with_replacement(range(C.nrows()),pi))):
		prd=prod([x[b] for b in a])
		vec=[1 for i in range(C.ncols())]
		for b in a:
			for i in range(C.ncols()):
				vec[i]*=C[b][i]
		vec=vector(vec)
		Mt.append(vec)
		Vc.append(prd)

	Mt=Matrix(Mt)
	Vc=vector(Vc)
	# ~ print(Mt.nrows())
	# ~ print(Mt.ncols())
	# ~ print(Mt.rank())

	K=Mt.left_kernel_matrix()
	# ~ print(K.nrows())
	# ~ print(K.ncols())

	I=K*vector(Vc)

	I=list(I)

	# ~ print(I)
	
	R=I[0].parent()
	x=R.gens()
	# ~ print(R,x)
	# ~ print(Ideal(I).dimension())
	d=l-1

	Code=[]
	# ~ print(C.nrows())
	# ~ print(C.ncols())
	# ~ print("A"*100)
	for a in tqdm(list(C.transpose())):
		
		St=[]
		
		for idx in itertools.combinations(range(len(a)),d):
			# ~ print(idx)
			Dct={x[ii]:a[ii] for ii in idx}
			
			Id2=[x[ii]-a[ii] for ii in idx]+[a.subs(Dct) for a in I[:2]]
			
			
			for sol in Ideal(Id2).variety():
				# ~ print(sol)
				b=vector(x).subs(sol)
				
				dist=sum([int(EL1!=EL2) for (EL1,EL2) in zip(a,b)])
				
				# ~ print(b,dist)
				if dist!=0:
					St.append((dist,tuple(b)))
		St=list(set(St))
		St.sort()
		# ~ print(St)
		if len(St)>0:
			print(len(Code))
			Code.append(St[0][1])
			# ~ print(St)
		
		if len(Code)>150:
			break
		
			# ~ print(Ideal(Id2).variety())
		# ~ exit(0)

	Code=Matrix(F,Code).transpose()
	
	# ~ print(Code.nrows())
	# ~ print(Code.ncols())
	
	
	# ~ print("R",power_code(Code,7).nrows(),Code.nrows())
	# ~ exit(0)
	
	Cd=power_code(Code,7)
	print("NR",Cd.nrows(),k)
	print("NC",Cd.ncols())
	if Cd.nrows()!=7*k-6:
		return ["A"]*n
	if Cd.nrows()>=Cd.ncols():
		return ["A"]*n
	x,alpha=Decrypt(Cd)

	Base=[pow(xel,pow(7,-1,q-1)) for xel in x]

	G=[[xel*pow(ael,i) for i in range(k)] for (xel,ael) in zip(Base,alpha)]

	G=Matrix(G).transpose()

	S=G.solve_left(Code)

	# ~ print(S)

	R=PolynomialRing(F,'a')
	a=R.gen()

	vec=vector([pow(a,i) for i in range(k)])

	V2=S*vec
	Mt=[]
	
	RESP=[]
	TOT=0
	for a in tqdm(list(C.transpose())):
		Sols=[]
		d=3
		for idx in itertools.combinations(range(len(a)),d):
			I=[]
			for ii1 in idx:
				for ii2 in idx:
					I.append(V2[ii1]*a[ii2]-V2[ii2]*a[ii1])
			
			pl=gcd(I)
			for (rt,mul) in pl.roots():
				# ~ print(r)
				Soln=vector(F,vec(rt))
				S2=S*Soln
				beta="A"
				for ii in idx:
					if S2[ii]==0:
						continue
					beta=a[ii]/S2[ii]
				assert(beta!="A")
				
				Soln*=beta
				# ~ print(Soln,beta,a,rt,I)
				Soln=vector(F,Soln)
				S2=S*Soln
				Delta=sum([int(S2[i]!=a[i]) for i in range(len(a))])
				
				Sols.append((Delta,tuple(S2)))
				# ~ assert(Soln!=-1)
				
				# ~ assert(Soln2==Soln or Soln2==-1)
		# ~ if Soln!=-1:
			# ~ break
		# ~ print(Soln)
		# ~ print(Sols)
		Sols=list(set(Sols))
		Sols.sort()
		
		if len(Sols)>0:
			RESP.append(Sols[0][1])
			# ~ print(Sols[0])
			TOT+=1
		else:
			RESP.append("A")
			# ~ print(-1)
	print("NREC",TOT)
	return RESP

import random

FINAL=[["A" for j in range(C.nrows())] for i in range(n)]
# ~ FINAL=["A" for i in range(n)]

while True:
	# ~ C=CORIGINAL
	St=random.sample(range(C.nrows()),l)
	
	C2=C[St,:]
	print(power_code(C2,pi).nrows())
	X=attack(C2)
	
	# ~ corrected2=corrected[:,St]
	
	newC=[["A" for j in range(C.nrows())] for i in range(n)]
	
	# ~ for i in range(n):
		# ~ for j in range(C.nrows()):
			# ~ newC[i][j]=C[j][i]
		# ~ if X[i]!="A":
			# ~ for j in range(l):
				# ~ pos=St[j]
				# ~ newC[i][pos]=X[i][j]
	
	# ~ print(newC)
	# ~ newC=Matrix(newC).transpose()
	# ~ C=newC
	
	# ~ for i in range(n):
		# ~ print(X[i],Gmatrix[i])
		# ~ if X[i]=="A":
			# ~ continue
		
		# ~ if FINAL[i]!="A":
			# ~ assert(list(FINAL[i])==list(X[i]))
		# ~ FINAL[i]=X[i]
	
	# ~ for i in range(n):
		# ~ if X[i]!="A":
			# ~ assert(list(X[i])==list(corrected2[i]))
	
	for i in range(n):
		if X[i]!="A":
			for j in range(l):
				pos=St[j]
				assert((FINAL[i][pos]=="A") or (FINAL[i][pos]==X[i][j]))
				FINAL[i][pos]=X[i][j]
				# ~ print(FINAL[i][pos],pos)
	
	print(FINAL)
	CD=[]		
	for j in range(l):
		W=True
		COL=[]
		for i in range(n):
			COL.append(FINAL[i][j])
		# ~ print(COL.count("A"),COL)
		if "A" not in COL:
			CD.append(vector(COL))
	
	print("LEN ",CD)
	
	if len(CD)>=4:
		break
	# ~ W=0
	# ~ for i in range(n):
		# ~ if FINAL[i]=="A":
			# ~ W+=1
	# ~ print("CURRENT",W)
	# ~ exit(0)
	# ~ if W==0:
		# ~ break

print("SOLUTION")
print(FINAL)
	
G=Matrix(CD)
G=G[:4]
PW=power_code(G,11)

print(binomial(G.nrows()+11-1,11))
print(PW.nrows())
print(PW.ncols())

X,ALPHA=Decrypt(PW)

X=[pow(xel,pow(11,-1,q-1)) for xel in X]

G=[[xel*pow(ael,i) for i in range(k)] for (xel,ael) in zip(X,ALPHA)]
G=Matrix(G)
G=G.transpose()
G=G.echelon_form()

# ~ print(
# ~ exit(0)


import hashlib
from Crypto.Cipher import AES

def sha256(x):
	return hashlib.sha256(str(x).encode()).digest()

key=sha256(G)

cipher=AES.new(key,AES.MODE_ECB)

print(cipher.decrypt(enc))
